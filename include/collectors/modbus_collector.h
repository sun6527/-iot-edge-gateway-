/**
 * @file    modbus_collector.h
 * @brief   Modbus 数据采集器 (RTU + TCP)
 *
 * 支持 Modbus RTU (RS-485) 和 Modbus TCP (Ethernet)
 * 使用 libmodbus 库进行协议处理
 */

#ifndef MODBUS_COLLECTOR_H
#define MODBUS_COLLECTOR_H

#include <QObject>
#include <QTimer>
#include <QMap>
#include <QString>
#include <memory>

#include "gateway_app.h"

/* Modbus 寄存器映射配置 */
struct ModbusRegister {
    int     address;        /* 寄存器起始地址 */
    int     count;          /* 寄存器数量 */
    int     type;           /* 0=线圈, 1=离散输入, 3=保持寄存器, 4=输入寄存器 */
    QString name;           /* 名称 */
    double  scale;          /* 缩放系数 */
    QString unit;           /* 单位 */
};

/* Modbus 设备配置 */
struct ModbusDevice {
    int     slaveId;                    /* 从站 ID */
    QString name;                       /* 设备名称 */
    bool    tcpMode;                    /* true=TCP, false=RTU */
    QString tcpHost;                    /* TCP 主机 (仅 TCP 模式) */
    int     tcpPort;                    /* TCP 端口 (仅 TCP 模式) */
    int     pollIntervalMs;             /* 轮询间隔 (ms) */
    QList<ModbusRegister> registers;    /* 要读取的寄存器列表 */
};

/* ========== Modbus 采集器 ========== */
class ModbusCollector : public QObject
{
    Q_OBJECT

public:
    explicit ModbusCollector(const QString &rtuPort,
                             int rtuBaud,
                             int rtuSlaveId,
                             QObject *parent = nullptr);
    ~ModbusCollector();

    /* 注册要采集的设备 */
    void addDevice(const ModbusDevice &device);
    void removeDevice(int slaveId);

    /* 启动/停止采集 */
    void startCollection();
    void stopCollection();

    /* 写单个寄存器（控制指令） */
    bool writeRegister(int slaveId, int address, uint16_t value);
    bool writeCoil(int slaveId, int address, bool value);

    /* 设置采集参数 */
    void setPollInterval(int slaveId, int ms);

signals:
    void dataCollected(const DeviceData &data);
    void deviceOnline(int slaveId, bool online);
    void errorOccurred(const QString &error);

private slots:
    void pollAllDevices();

private:
    bool connectRtu();
    bool connectTcp(const QString &host, int port);
    void disconnectDevice(int slaveId);
    QList<double> readRegisters(int slaveId, const ModbusRegister &reg);
    void parseAndEmit(int slaveId, const ModbusDevice &device,
                      const QMap<int, QList<double>> &values);

    struct ModbusContext;  /* opaque, wraps modbus_t* */
    QMap<int, std::shared_ptr<ModbusContext>> m_rtuContexts;  /* slaveId -> modbus_t */
    QMap<int, std::shared_ptr<ModbusContext>> m_tcpContexts;

    QString m_rtuPort;
    int     m_rtuBaud;
    int     m_defaultSlaveId;

    QMap<int, ModbusDevice> m_devices;      /* slaveId -> device config */
    QTimer *m_pollTimer;
    bool    m_running;

    /* 统计 */
    int     m_pollCount;
    int     m_errorCount;
};

#endif /* MODBUS_COLLECTOR_H */
