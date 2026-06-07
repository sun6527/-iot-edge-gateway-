/**
 * @file    gateway_app.h
 * @brief   物联网边缘智能网关 - 主控模块
 *
 * 负责各子系统（采集器、网络、存储、UI）的初始化、
 * 协调与生命周期管理。采用多线程架构：
 *   - 主线程：Qt UI 事件循环
 *   - 采集线程：Modbus + CAN 轮询
 *   - 网络线程：MQTT 通信
 *
 * Author: Sun Zhuang
 */

#ifndef GATEWAY_APP_H
#define GATEWAY_APP_H

#include <QObject>
#include <QThread>
#include <QJsonObject>
#include <QTimer>
#include <memory>

class ModbusCollector;
class CanCollector;
class MqttClient;
class Database;
class MainWindow;

/* ========== 网关配置 ========== */
struct GatewayConfig {
    /* Modbus RTU */
    QString modbusRtuPort;      /* 串口设备路径 */
    int     modbusRtuBaud;
    int     modbusRtuSlaveId;

    /* Modbus TCP */
    QString modbusTcpHost;
    int     modbusTcpPort;

    /* CAN */
    QString canInterface;       /* SocketCAN 接口名 */

    /* MQTT */
    QString mqttBroker;
    int     mqttPort;
    QString mqttClientId;
    int     mqttKeepAlive;
    bool    mqttTls;

    /* Database */
    QString dbPath;
    int     dbCacheSize;

    /* 读取配置 */
    static GatewayConfig fromJson(const QJsonObject &json);
};

/* ========== 设备数据 ========== */
struct DeviceData {
    QString  deviceId;
    QString  deviceType;        /* modbus_rtu | modbus_tcp | can */
    QDateTime timestamp;
    double   temperature;       /* 温度 (°C) */
    double   humidity;          /* 湿度 (%) */
    double   motorSpeed;        /* 电机转速 (RPM) */
    double   voltage;           /* 电压 (V) */
    double   current;           /* 电流 (A) */
    int      runningStatus;     /* 0=停机, 1=运行, 2=告警, 3=故障 */
    QJsonObject extraData;      /* 扩展数据 */

    QJsonObject toJson() const;
};

/* ========== 网关主控 ========== */
class GatewayApp : public QObject
{
    Q_OBJECT

public:
    explicit GatewayApp(const GatewayConfig &config, QObject *parent = nullptr);
    ~GatewayApp();

    bool initialize();
    void start();
    void stop();

signals:
    void started();
    void stopped();
    void deviceDataReceived(const DeviceData &data);
    void gatewayStatusChanged(const QString &status);
    void errorOccurred(const QString &module, const QString &error);

private slots:
    void onDeviceDataReceived(const DeviceData &data);
    void onMqttConnected();
    void onMqttDisconnected();
    void onMqttMessageReceived(const QString &topic, const QByteArray &payload);
    void onCollectorError(const QString &collector, const QString &error);
    void onCacheFlushTick();

private:
    void initCollectors();
    void initNetwork();
    void initStorage();
    void initTimers();
    void connectSignals();
    void flushCachedData();

    GatewayConfig   m_config;

    /* 采集器 */
    std::unique_ptr<ModbusCollector> m_modbusCollector;
    std::unique_ptr<CanCollector>    m_canCollector;
    QThread *m_collectorThread;

    /* 网络 */
    std::unique_ptr<MqttClient> m_mqttClient;
    QThread *m_networkThread;

    /* 存储 */
    std::unique_ptr<Database> m_database;

    /* UI */
    MainWindow *m_mainWindow;

    /* 定时器 */
    QTimer *m_cacheFlushTimer;

    bool m_running;
};

#endif /* GATEWAY_APP_H */
