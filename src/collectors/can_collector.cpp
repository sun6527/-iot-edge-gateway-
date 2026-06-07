/**
 * @file    can_collector.cpp
 * @brief   CAN 总线数据采集器实现
 *
 * 基于 Qt QCanBus (SocketCAN 插件) 进行 CAN 2.0B 帧收发
 */

#include "collectors/can_collector.h"

#include <QCanBus>
#include <QDebug>
#include <QThread>
#include <cmath>

/* ========== 构造与析构 ========== */
CanCollector::CanCollector(const QString &interface, QObject *parent)
    : QObject(parent)
    , m_interfaceName(interface)
    , m_canDevice(nullptr)
    , m_reconnectTimer(new QTimer(this))
    , m_running(false)
    , m_rxFrameCount(0)
    , m_txFrameCount(0)
    , m_errorCount(0)
{
    /* 重连定时器：每 3s 尝试重连 */
    m_reconnectTimer->setInterval(3000);
    connect(m_reconnectTimer, &QTimer::timeout,
            this, &CanCollector::checkConnection);
}

CanCollector::~CanCollector()
{
    stopCollection();
}

/* ========== 添加帧解析规则 ========== */
void CanCollector::addFrameRule(const CanFrameRule &rule)
{
    m_frameRules.append(rule);
    qInfo() << "[CAN] Frame rule added:" << rule.name
            << "ID=0x" << Qt::hex << rule.canId;
}

/* ========== 启动采集 ========== */
bool CanCollector::startCollection()
{
    m_running = true;

    /* 创建 CAN 设备 */
    QString errorString;
    m_canDevice = QCanBus::instance()->createDevice(
        QStringLiteral("socketcan"), m_interfaceName, &errorString
    );

    if (!m_canDevice) {
        qWarning() << "[CAN] Failed to create device:" << errorString;
        emit errorOccurred(errorString);
        m_reconnectTimer->start(); /* 开始重连 */
        return false;
    }

    /* 配置 CAN 设备 */
    m_canDevice->setConfigurationParameter(
        QCanBusDevice::BitRateKey, QVariant(500000)); /* 500 kbps */

    /* 连接信号 */
    connect(m_canDevice.get(), &QCanBusDevice::framesReceived,
            this, &CanCollector::onFrameReceived);
    connect(m_canDevice.get(), &QCanBusDevice::errorOccurred,
            this, &CanCollector::onDeviceError);
    connect(m_canDevice.get(), &QCanBusDevice::stateChanged,
            this, &CanCollector::onDeviceStateChanged);

    /* 连接设备 */
    if (!m_canDevice->connectDevice()) {
        qWarning() << "[CAN] Failed to connect";
        emit errorOccurred("Connection failed");
        m_reconnectTimer->start();
        return false;
    }

    qInfo() << "[CAN] Connected to" << m_interfaceName;
    emit connected();
    return true;
}

/* ========== 停止采集 ========== */
void CanCollector::stopCollection()
{
    m_running = false;
    m_reconnectTimer->stop();

    if (m_canDevice) {
        m_canDevice->disconnectDevice();
        m_canDevice.reset();
    }

    qInfo() << "[CAN] Collection stopped. RX frames:" << m_rxFrameCount
            << "TX frames:" << m_txFrameCount << "errors:" << m_errorCount;
    emit disconnected();
}

/* ========== 发送 CAN 帧 ========== */
bool CanCollector::sendFrame(uint32_t canId, const QByteArray &data)
{
    if (!m_canDevice || !isConnected()) return false;

    QCanBusFrame frame;
    frame.setFrameId(canId);
    frame.setPayload(QByteArray(data.left(8))); /* CAN 2.0B 最大 8 字节 */
    frame.setExtendedFrameFormat(canId > 0x7FF);

    bool ok = m_canDevice->writeFrame(frame);
    if (ok) m_txFrameCount++;
    return ok;
}

/* ========== 状态查询 ========== */
bool CanCollector::isConnected() const
{
    return m_canDevice && m_canDevice->state() == QCanBusDevice::ConnectedState;
}

QString CanCollector::interfaceName() const
{
    return m_interfaceName;
}

/* ========== 接收 CAN 帧 ========== */
void CanCollector::onFrameReceived()
{
    if (!m_canDevice) return;

    while (m_canDevice->framesAvailable()) {
        QCanBusFrame frame = m_canDevice->readFrame();
        m_rxFrameCount++;

        uint32_t canId = frame.frameId();
        QByteArray data = frame.payload();

        emit canFrameReceived(canId, data);

        /* 根据规则解析 */
        parseCanFrame(frame);
    }
}

/* ========== 解析 CAN 帧 ========== */
void CanCollector::parseCanFrame(const QCanBusFrame &frame)
{
    uint32_t canId = frame.frameId();
    QByteArray data = frame.payload();

    /* 匹配解析规则 */
    for (const auto &rule : m_frameRules) {
        if ((canId & rule.canMask) == (rule.canId & rule.canMask)) {
            DeviceData deviceData;

            if (rule.deviceType == "motor") {
                deviceData = extractMotorData(canId, data);
            } else if (rule.deviceType == "encoder") {
                deviceData = extractEncoderData(canId, data);
            } else {
                continue;
            }

            deviceData.deviceId  = rule.name;
            deviceData.deviceType = rule.deviceType;
            deviceData.timestamp  = QDateTime::currentDateTime();
            deviceData.runningStatus = 1;

            emit dataCollected(deviceData);
        }
    }
}

/* ========== 电机数据解析 ========== */
DeviceData CanCollector::extractMotorData(uint32_t canId, const QByteArray &data)
{
    /* CANopen 风格电机状态帧:
     * Byte 0-1: 转速 (int16, 单位 1 RPM, LSB)
     * Byte 2-3: 电流 (int16, 单位 0.1A, LSB)
     * Byte 4-5: 电压 (int16, 单位 0.1V, LSB)
     * Byte 6:   温度 (int8, 单位 1°C)
     * Byte 7:   状态标志
     */
    DeviceData d;
    d.motorSpeed  = extractInt16LE(data, 0, 1.0);   /* RPM */
    d.current     = extractInt16LE(data, 2, 0.1);   /* A */
    d.voltage     = extractInt16LE(data, 4, 0.1);   /* V */
    d.temperature = (int8_t)data.value(6, 0);        /* °C */

    uint8_t status = (uint8_t)data.value(7, 0);
    d.runningStatus = (status & 0x01) ? 1 : 0;       /* bit0: 运行/停机 */
    if (status & 0x04) d.runningStatus = 2;          /* bit2: 告警 */
    if (status & 0x08) d.runningStatus = 3;          /* bit3: 故障 */

    d.extraData["can_id"] = (int)canId;
    d.extraData["status_byte"] = status;
    return d;
}

/* ========== 编码器数据解析 ========== */
DeviceData CanCollector::extractEncoderData(uint32_t canId, const QByteArray &data)
{
    /* 编码器位置帧:
     * Byte 0-3: 位置值 (int32, LSB)
     * Byte 4-5: 速度 (int16, 单位 RPM, LSB)
     */
    DeviceData d;
    int32_t position = (int32_t)(
        ((uint8_t)data.value(0, 0)) |
        ((uint8_t)data.value(1, 0) << 8) |
        ((uint8_t)data.value(2, 0) << 16) |
        ((uint8_t)data.value(3, 0) << 24)
    );
    d.motorSpeed = extractInt16LE(data, 4, 1.0);   /* RPM */
    d.extraData["position"] = position;
    d.extraData["can_id"] = (int)canId;
    return d;
}

/* ========== 辅助函数 ========== */
double CanCollector::extractInt16LE(const QByteArray &data, int offset, double scale)
{
    if (data.size() < offset + 2) return 0;
    int16_t val = (int16_t)(
        ((uint8_t)data.value(offset, 0)) |
        ((uint8_t)data.value(offset + 1, 0) << 8)
    );
    return val * scale;
}

/* ========== 错误处理 ========== */
void CanCollector::onDeviceError(QCanBusDevice::CanBusError error)
{
    m_errorCount++;
    QString errStr = m_canDevice ? m_canDevice->errorString()
                                 : QString("CAN error code=%1").arg(error);
    qWarning() << "[CAN] Error:" << errStr;
    emit errorOccurred(errStr);
}

void CanCollector::onDeviceStateChanged(QCanBusDevice::CanBusDeviceState state)
{
    qDebug() << "[CAN] State changed:" << state;
    if (state == QCanBusDevice::UnconnectedState && m_running) {
        m_reconnectTimer->start();
        emit disconnected();
    }
}

/* ========== 重连检查 ========== */
void CanCollector::checkConnection()
{
    if (!m_running) return;
    if (isConnected()) {
        m_reconnectTimer->stop();
        return;
    }

    qInfo() << "[CAN] Attempting reconnection to" << m_interfaceName << "...";
    m_canDevice.reset();
    startCollection();
}
