/**
 * @file    gateway_app.cpp
 * @brief   网关主控模块实现
 */

#include "gateway_app.h"
#include "collectors/modbus_collector.h"
#include "collectors/can_collector.h"
#include "network/mqtt_client.h"
#include "storage/database.h"
#include "ui/main_window.h"

#include <QJsonObject>
#include <QJsonArray>
#include <QDebug>
#include <QThread>

/* ========== GatewayConfig 实现 ========== */
GatewayConfig GatewayConfig::fromJson(const QJsonObject &json)
{
    GatewayConfig cfg;

    /* Modbus RTU */
    QJsonObject rtu = json["modbus_rtu"].toObject();
    if (!rtu.isEmpty()) {
        cfg.modbusRtuPort    = rtu["port"].toString("/dev/ttyUSB0");
        cfg.modbusRtuBaud    = rtu["baud"].toInt(9600);
        cfg.modbusRtuSlaveId = rtu["slave_id"].toInt(1);
    }

    /* Modbus TCP */
    QJsonObject tcp = json["modbus_tcp"].toObject();
    if (!tcp.isEmpty()) {
        cfg.modbusTcpHost = tcp["host"].toString("192.168.1.100");
        cfg.modbusTcpPort = tcp["port"].toInt(502);
    }

    /* CAN */
    QJsonObject can = json["can"].toObject();
    if (!can.isEmpty()) {
        cfg.canInterface = can["interface"].toString("can0");
    }

    /* MQTT */
    QJsonObject mqtt = json["mqtt"].toObject();
    if (!mqtt.isEmpty()) {
        cfg.mqttBroker    = mqtt["broker"].toString("localhost");
        cfg.mqttPort      = mqtt["port"].toInt(1883);
        cfg.mqttClientId  = mqtt["client_id"].toString("edge-gateway-001");
        cfg.mqttKeepAlive = mqtt["keep_alive"].toInt(60);
        cfg.mqttTls       = mqtt["tls"].toBool(false);
    }

    /* Database */
    QJsonObject db = json["database"].toObject();
    if (!db.isEmpty()) {
        cfg.dbPath      = db["path"].toString("gateway_data.db");
        cfg.dbCacheSize = db["cache_size"].toInt(10000);
    }

    return cfg;
}

/* ========== DeviceData 实现 ========== */
QJsonObject DeviceData::toJson() const
{
    QJsonObject obj;
    obj["device_id"]      = deviceId;
    obj["device_type"]    = deviceType;
    obj["timestamp"]      = timestamp.toString(Qt::ISODate);
    obj["temperature"]    = temperature;
    obj["humidity"]       = humidity;
    obj["motor_speed"]    = motorSpeed;
    obj["voltage"]        = voltage;
    obj["current"]        = current;
    obj["running_status"] = runningStatus;
    if (!extraData.isEmpty()) {
        obj["extra"] = extraData;
    }
    return obj;
}

/* ========== GatewayApp 构造与析构 ========== */
GatewayApp::GatewayApp(const GatewayConfig &config, QObject *parent)
    : QObject(parent)
    , m_config(config)
    , m_collectorThread(nullptr)
    , m_networkThread(nullptr)
    , m_mainWindow(nullptr)
    , m_cacheFlushTimer(nullptr)
    , m_running(false)
{
}

GatewayApp::~GatewayApp()
{
    stop();
}

/* ========== 初始化 ========== */
bool GatewayApp::initialize()
{
    qInfo() << "[Gateway] Initializing subsystems...";

    /* 存储层 */
    initStorage();
    if (!m_database) {
        emit errorOccurred("Database", "Failed to initialize database");
        return false;
    }

    /* 采集层 */
    initCollectors();

    /* 网络层 */
    initNetwork();

    /* UI 层 */
    m_mainWindow = new MainWindow();
    m_mainWindow->show();

    /* 定时器 */
    initTimers();

    /* 连接信号 */
    connectSignals();

    qInfo() << "[Gateway] All subsystems initialized successfully";
    return true;
}

/* ========== 启动 ========== */
void GatewayApp::start()
{
    if (m_running) return;
    m_running = true;

    qInfo() << "[Gateway] Starting...";

    /* 启动采集线程 */
    m_collectorThread->start();

    /* 启动网络线程 */
    m_networkThread->start();

    /* 启动 MQTT 连接 */
    QMetaObject::invokeMethod(m_mqttClient.get(), "connectToBroker",
                              Qt::QueuedConnection);

    /* 启动采集器 */
    QMetaObject::invokeMethod(m_modbusCollector.get(), "startCollection",
                              Qt::QueuedConnection);
    QMetaObject::invokeMethod(m_canCollector.get(), "startCollection",
                              Qt::QueuedConnection);

    /* 启动缓存冲洗定时器 */
    m_cacheFlushTimer->start();

    emit started();
    emit gatewayStatusChanged("RUNNING");
}

/* ========== 停止 ========== */
void GatewayApp::stop()
{
    if (!m_running) return;
    m_running = false;

    qInfo() << "[Gateway] Stopping...";

    /* 停止定时器 */
    if (m_cacheFlushTimer) m_cacheFlushTimer->stop();

    /* 停止采集 */
    if (m_modbusCollector) {
        QMetaObject::invokeMethod(m_modbusCollector.get(), "stopCollection",
                                  Qt::BlockingQueuedConnection);
    }
    if (m_canCollector) {
        QMetaObject::invokeMethod(m_canCollector.get(), "stopCollection",
                                  Qt::BlockingQueuedConnection);
    }

    /* 断开 MQTT */
    if (m_mqttClient) {
        QMetaObject::invokeMethod(m_mqttClient.get(), "disconnectFromBroker",
                                  Qt::BlockingQueuedConnection);
    }

    /* 冲洗剩余缓存数据 */
    flushCachedData();

    /* 停止线程 */
    if (m_collectorThread) {
        m_collectorThread->quit();
        m_collectorThread->wait(5000);
    }
    if (m_networkThread) {
        m_networkThread->quit();
        m_networkThread->wait(5000);
    }

    emit stopped();
    emit gatewayStatusChanged("STOPPED");
}

/* ========== 初始化采集层 ========== */
void GatewayApp::initCollectors()
{
    m_collectorThread = new QThread(this);

    /* Modbus 采集器 */
    m_modbusCollector = std::make_unique<ModbusCollector>(
        m_config.modbusRtuPort,
        m_config.modbusRtuBaud,
        m_config.modbusRtuSlaveId
    );
    m_modbusCollector->moveToThread(m_collectorThread);

    /* 配置 Modbus TCP 设备 */
    ModbusDevice tcpDevice;
    tcpDevice.slaveId       = 1;
    tcpDevice.name          = "VFD-001";
    tcpDevice.tcpMode       = true;
    tcpDevice.tcpHost       = m_config.modbusTcpHost;
    tcpDevice.tcpPort       = m_config.modbusTcpPort;
    tcpDevice.pollIntervalMs = 200;
    /* 保持寄存器: 频率(0x1000), 电流(0x1001), 电压(0x1002), 转速(0x1003), 温度(0x1004) */
    tcpDevice.registers.append({0x1000, 1, 3, "frequency",  0.01, "Hz"});
    tcpDevice.registers.append({0x1001, 1, 3, "current",    0.1,  "A"});
    tcpDevice.registers.append({0x1002, 1, 3, "voltage",    0.1,  "V"});
    tcpDevice.registers.append({0x1003, 1, 3, "speed",      1.0,  "RPM"});
    tcpDevice.registers.append({0x1004, 1, 3, "temperature", 0.1, "°C"});
    m_modbusCollector->addDevice(tcpDevice);

    /* 配置 Modbus RTU 设备 */
    ModbusDevice rtuDevice;
    rtuDevice.slaveId        = m_config.modbusRtuSlaveId;
    rtuDevice.name           = "TH-Sensor-001";
    rtuDevice.tcpMode        = false;
    rtuDevice.pollIntervalMs = 500;
    /* 输入寄存器: 温度(0x0000), 湿度(0x0001) */
    rtuDevice.registers.append({0x0000, 1, 4, "temperature", 0.1, "°C"});
    rtuDevice.registers.append({0x0001, 1, 4, "humidity",    0.1, "%"});
    m_modbusCollector->addDevice(rtuDevice);

    /* CAN 采集器 */
    m_canCollector = std::make_unique<CanCollector>(m_config.canInterface);
    m_canCollector->moveToThread(m_collectorThread);

    /* 配置 CAN 帧解析规则 */
    CanFrameRule motorRule;
    motorRule.canId      = 0x181;   /* 电机状态帧 */
    motorRule.canMask    = 0x7FF;
    motorRule.name       = "Motor Status";
    motorRule.deviceType = "motor";
    m_canCollector->addFrameRule(motorRule);

    CanFrameRule encoderRule;
    encoderRule.canId      = 0x281;  /* 编码器位置帧 */
    encoderRule.canMask    = 0x7FF;
    encoderRule.name       = "Encoder Data";
    encoderRule.deviceType = "encoder";
    m_canCollector->addFrameRule(encoderRule);
}

/* ========== 初始化网络层 ========== */
void GatewayApp::initNetwork()
{
    m_networkThread = new QThread(this);

    m_mqttClient = std::make_unique<MqttClient>(
        m_config.mqttBroker,
        m_config.mqttPort,
        m_config.mqttClientId,
        m_config.mqttTls
    );
    m_mqttClient->moveToThread(m_networkThread);

    /* 设置遗嘱消息 */
    QJsonObject will;
    will["client_id"] = m_config.mqttClientId;
    will["status"] = "offline";
    will["timestamp"] = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
    QJsonDocument willDoc(will);
    m_mqttClient->setWillMessage(
        QString(TOPIC_WILL).replace("{id}", m_config.mqttClientId),
        willDoc.toJson(QJsonDocument::Compact),
        1,  /* QoS 1 */
        true /* retain */
    );
}

/* ========== 初始化存储层 ========== */
void GatewayApp::initStorage()
{
    m_database = std::make_unique<Database>(m_config.dbPath);
    if (!m_database->initialize()) {
        qCritical() << "[Gateway] Database initialization failed";
        m_database.reset();
    }
}

/* ========== 初始化定时器 ========== */
void GatewayApp::initTimers()
{
    m_cacheFlushTimer = new QTimer(this);
    m_cacheFlushTimer->setInterval(5000); /* 每 5s 冲洗缓存 */
    connect(m_cacheFlushTimer, &QTimer::timeout,
            this, &GatewayApp::onCacheFlushTick);
}

/* ========== 连接信号 ========== */
void GatewayApp::connectSignals()
{
    /* Modbus → Gateway */
    connect(m_modbusCollector.get(), &ModbusCollector::dataCollected,
            this, &GatewayApp::onDeviceDataReceived);
    connect(m_modbusCollector.get(), &ModbusCollector::errorOccurred,
            this, [this](const QString &err) { onCollectorError("Modbus", err); });

    /* CAN → Gateway */
    connect(m_canCollector.get(), &CanCollector::dataCollected,
            this, &GatewayApp::onDeviceDataReceived);
    connect(m_canCollector.get(), &CanCollector::errorOccurred,
            this, [this](const QString &err) { onCollectorError("CAN", err); });

    /* MQTT → Gateway */
    connect(m_mqttClient.get(), &MqttClient::connected,
            this, &GatewayApp::onMqttConnected);
    connect(m_mqttClient.get(), &MqttClient::disconnected,
            this, &GatewayApp::onMqttDisconnected);
    connect(m_mqttClient.get(), &MqttClient::messageReceived,
            this, &GatewayApp::onMqttMessageReceived);

    /* Gateway → UI */
    connect(this, &GatewayApp::deviceDataReceived,
            m_mainWindow, &MainWindow::updateDeviceData);
}

/* ========== 数据处理 ========== */
void GatewayApp::onDeviceDataReceived(const DeviceData &data)
{
    /* 1. 写入数据库 */
    if (m_database) {
        m_database->insertDeviceData(data);
    }

    /* 2. 通过 MQTT 上报 */
    if (m_mqttClient && m_mqttClient->isConnected()) {
        m_mqttClient->publishDeviceData(data);
    } else if (m_mqttClient) {
        /* 离线缓存 */
        QJsonDocument doc(data.toJson());
        m_mqttClient->cacheMessage(
            QString(TOPIC_DATA_REPORT).replace("{id}", m_config.mqttClientId),
            doc.toJson(QJsonDocument::Compact),
            1
        );
    }

    /* 3. 通知 UI */
    emit deviceDataReceived(data);
}

/* ========== MQTT 回调 ========== */
void GatewayApp::onMqttConnected()
{
    qInfo() << "[Gateway] MQTT connected";
    m_mainWindow->updateConnectionStatus(true, m_modbusCollector ? true : false,
                                         m_canCollector ? m_canCollector->isConnected() : false);

    /* 订阅指令话题 */
    QString cmdTopic = QString(TOPIC_CMD_REQUEST).replace("{id}", m_config.mqttClientId);
    m_mqttClient->subscribe(cmdTopic, 1);
}

void GatewayApp::onMqttDisconnected()
{
    qInfo() << "[Gateway] MQTT disconnected";
    m_mainWindow->updateConnectionStatus(false, m_modbusCollector ? true : false,
                                         m_canCollector ? m_canCollector->isConnected() : false);
}

void GatewayApp::onMqttMessageReceived(const QString &topic, const QByteArray &payload)
{
    qDebug() << "[Gateway] MQTT message on" << topic << ":" << payload;

    /* 解析控制指令 */
    QJsonDocument doc = QJsonDocument::fromJson(payload);
    if (doc.isNull()) return;

    QJsonObject cmd = doc.object();
    QString action = cmd["action"].toString();

    if (action == "set_register") {
        /* 写 Modbus 寄存器 */
        int slaveId  = cmd["slave_id"].toInt();
        int address  = cmd["address"].toInt();
        int value    = cmd["value"].toInt();
        QMetaObject::invokeMethod(m_modbusCollector.get(), "writeRegister",
                                  Qt::QueuedConnection,
                                  Q_ARG(int, slaveId),
                                  Q_ARG(int, address),
                                  Q_ARG(uint16_t, (uint16_t)value));
    }
    else if (action == "set_coil") {
        int slaveId = cmd["slave_id"].toInt();
        int address = cmd["address"].toInt();
        bool value  = cmd["value"].toBool();
        QMetaObject::invokeMethod(m_modbusCollector.get(), "writeCoil",
                                  Qt::QueuedConnection,
                                  Q_ARG(int, slaveId),
                                  Q_ARG(int, address),
                                  Q_ARG(bool, value));
    }
    else if (action == "send_can") {
        uint32_t canId = cmd["can_id"].toInt();
        QByteArray data = QByteArray::fromHex(cmd["data"].toString().toUtf8());
        QMetaObject::invokeMethod(m_canCollector.get(), "sendFrame",
                                  Qt::QueuedConnection,
                                  Q_ARG(uint32_t, canId),
                                  Q_ARG(QByteArray, data));
    }
}

/* ========== 采集错误 ========== */
void GatewayApp::onCollectorError(const QString &collector, const QString &error)
{
    qWarning() << "[Gateway]" << collector << "error:" << error;
    emit errorOccurred(collector, error);
}

/* ========== 缓存冲洗 ========== */
void GatewayApp::onCacheFlushTick()
{
    flushCachedData();

    /* 如果 MQTT 在线，补传未同步的数据库记录 */
    if (m_mqttClient && m_mqttClient->isConnected() && m_database) {
        QList<DeviceData> unsynced = m_database->getUnsyncedData(50);
        for (const auto &data : unsynced) {
            m_mqttClient->publishDeviceData(data);
        }
    }
}

/* ========== 冲洗缓存数据 ========== */
void GatewayApp::flushCachedData()
{
    if (!m_mqttClient || !m_mqttClient->isConnected()) return;

    /* MQTT 缓存消息补发 */
    int cached = m_mqttClient->cachedMessageCount();
    if (cached > 0) {
        qInfo() << "[Gateway] Flushing" << cached << "cached MQTT messages";
        /* cached messages are handled inside MqttClient */
    }
}
