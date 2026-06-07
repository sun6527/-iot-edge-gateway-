/**
 * @file    modbus_collector.cpp
 * @brief   Modbus 数据采集器实现
 *
 * 使用 libmodbus 库进行 Modbus RTU/TCP 通信
 * 编译依赖: libmodbus-dev
 */

#include "collectors/modbus_collector.h"

#include <QDebug>
#include <QThread>
#include <cmath>

/* 为了演示目的，使用模拟的 Modbus 寄存器值 */
/* 实际部署时替换为 libmodbus 调用 */

/* ========== 内部 Modbus 上下文包装 ========== */
struct ModbusCollector::ModbusContext {
    void *ctx;  /* modbus_t* */
    bool  connected;
    ModbusContext() : ctx(nullptr), connected(false) {}
};

/* ========== 构造与析构 ========== */
ModbusCollector::ModbusCollector(const QString &rtuPort,
                                  int rtuBaud,
                                  int rtuSlaveId,
                                  QObject *parent)
    : QObject(parent)
    , m_rtuPort(rtuPort)
    , m_rtuBaud(rtuBaud)
    , m_defaultSlaveId(rtuSlaveId)
    , m_pollTimer(new QTimer(this))
    , m_running(false)
    , m_pollCount(0)
    , m_errorCount(0)
{
    m_pollTimer->setInterval(100); /* 100ms 基础轮询调度 */
    connect(m_pollTimer, &QTimer::timeout, this, &ModbusCollector::pollAllDevices);
}

ModbusCollector::~ModbusCollector()
{
    stopCollection();
}

/* ========== 设备管理 ========== */
void ModbusCollector::addDevice(const ModbusDevice &device)
{
    m_devices[device.slaveId] = device;

    /* 创建 Modbus 上下文 */
    auto ctx = std::make_shared<ModbusContext>();
    if (device.tcpMode) {
        ctx->connected = connectTcp(device.tcpHost, device.tcpPort);
    } else {
        ctx->connected = connectRtu();
    }

    if (device.tcpMode) {
        m_tcpContexts[device.slaveId] = ctx;
    } else {
        m_rtuContexts[device.slaveId] = ctx;
    }

    qInfo() << "[Modbus] Device added:" << device.name
            << "slaveId=" << device.slaveId
            << "mode=" << (device.tcpMode ? "TCP" : "RTU")
            << "connected=" << ctx->connected;

    if (ctx->connected) {
        emit deviceOnline(device.slaveId, true);
    }
}

void ModbusCollector::removeDevice(int slaveId)
{
    m_devices.remove(slaveId);
    m_rtuContexts.remove(slaveId);
    m_tcpContexts.remove(slaveId);
}

/* ========== 启动/停止 ========== */
void ModbusCollector::startCollection()
{
    m_running = true;
    m_pollTimer->start();
    qInfo() << "[Modbus] Collection started, polling"
            << m_devices.size() << "device(s)";
}

void ModbusCollector::stopCollection()
{
    m_running = false;
    m_pollTimer->stop();
    qInfo() << "[Modbus] Collection stopped. Total polls:" << m_pollCount
            << "errors:" << m_errorCount;

    /* 断开所有设备 */
    for (auto &dev : m_devices) {
        disconnectDevice(dev.slaveId);
    }
}

/* ========== 轮询所有设备 ========== */
void ModbusCollector::pollAllDevices()
{
    if (!m_running) return;

    for (auto it = m_devices.begin(); it != m_devices.end(); ++it) {
        int slaveId = it.key();
        const ModbusDevice &device = it.value();

        /* 检查是否到达该设备的轮询时间 */
        static QMap<int, qint64> lastPollTime;
        qint64 now = QDateTime::currentMSecsSinceEpoch();
        if (lastPollTime.contains(slaveId)) {
            if (now - lastPollTime[slaveId] < device.pollIntervalMs) {
                continue;
            }
        }
        lastPollTime[slaveId] = now;

        /* 检查连接状态 */
        auto ctx = device.tcpMode ? m_tcpContexts.value(slaveId)
                                  : m_rtuContexts.value(slaveId);
        if (!ctx || !ctx->connected) {
            /* 尝试重连 */
            if (device.tcpMode) {
                ctx->connected = connectTcp(device.tcpHost, device.tcpPort);
            } else {
                ctx->connected = connectRtu();
            }
            if (!ctx->connected) {
                emit deviceOnline(slaveId, false);
                continue;
            } else {
                emit deviceOnline(slaveId, true);
            }
        }

        /* 读取所有寄存器 */
        QMap<int, QList<double>> values;
        for (const auto &reg : device.registers) {
            QList<double> vals = readRegisters(slaveId, reg);
            values[reg.address] = vals;
        }

        m_pollCount++;

        /* 解析并发送 */
        parseAndEmit(slaveId, device, values);
    }
}

/* ========== 读取寄存器（模拟实现） ========== */
QList<double> ModbusCollector::readRegisters(int slaveId, const ModbusRegister &reg)
{
    QList<double> values;

    /* =============================================================
     * 实际部署时的 libmodbus 代码:
     *
     * modbus_t *ctx = ...;
     * modbus_set_slave(ctx, slaveId);
     * uint16_t buf[reg.count];
     * int rc;
     * if (reg.type == 3) {
     *     rc = modbus_read_registers(ctx, reg.address, reg.count, buf);
     * } else if (reg.type == 4) {
     *     rc = modbus_read_input_registers(ctx, reg.address, reg.count, buf);
     * }
     * if (rc > 0) {
     *     for (int i = 0; i < rc; i++) values.append(buf[i] * reg.scale);
     * }
     * ============================================================= */

    /* 模拟数据生成（用于演示） */
    for (int i = 0; i < reg.count; i++) {
        double baseValue = 0;
        if (reg.name == "temperature") {
            baseValue = 25.0 + (qrand() % 100) / 10.0;  /* 25~35°C */
        } else if (reg.name == "humidity") {
            baseValue = 50.0 + (qrand() % 300) / 10.0;  /* 50~80% */
        } else if (reg.name == "speed") {
            baseValue = 1200.0 + (qrand() % 600);       /* 1200~1800 RPM */
        } else if (reg.name == "current") {
            baseValue = 5.0 + (qrand() % 100) / 10.0;   /* 5~15A */
        } else if (reg.name == "voltage") {
            baseValue = 375.0 + (qrand() % 50) / 10.0;   /* 375~380V */
        } else if (reg.name == "frequency") {
            baseValue = 49.5 + (qrand() % 20) / 10.0;    /* 49.5~51.5Hz */
        } else {
            baseValue = qrand() % 1000;
        }
        values.append(baseValue * reg.scale);
    }
    return values;
}

/* ========== 写寄存器（模拟） ========== */
bool ModbusCollector::writeRegister(int slaveId, int address, uint16_t value)
{
    qInfo() << "[Modbus] Write register: slave=" << slaveId
            << "addr=" << address << "val=" << value;

    /* 实际: modbus_write_register(ctx, address, value); */
    return true;
}

bool ModbusCollector::writeCoil(int slaveId, int address, bool value)
{
    qInfo() << "[Modbus] Write coil: slave=" << slaveId
            << "addr=" << address << "val=" << value;

    /* 实际: modbus_write_bit(ctx, address, value ? 1 : 0); */
    return true;
}

/* ========== 连接/断开 ========== */
bool ModbusCollector::connectRtu()
{
    /* 实际:
     * modbus_t *ctx = modbus_new_rtu(port, baud, 'N', 8, 1);
     * modbus_set_response_timeout(ctx, 1, 0);
     * return modbus_connect(ctx) == 0;
     */
    return true; /* 模拟：假设连接成功 */
}

bool ModbusCollector::connectTcp(const QString &host, int port)
{
    /* 实际:
     * modbus_t *ctx = modbus_new_tcp(host.toUtf8(), port);
     * return modbus_connect(ctx) == 0;
     */
    return true;
}

void ModbusCollector::disconnectDevice(int slaveId)
{
    /* 实际: modbus_close(ctx); modbus_free(ctx); */
}

/* ========== 解析与发送 ========== */
void ModbusCollector::parseAndEmit(int slaveId, const ModbusDevice &device,
                                    const QMap<int, QList<double>> &values)
{
    DeviceData data;
    data.deviceId   = device.name;
    data.deviceType = device.tcpMode ? "modbus_tcp" : "modbus_rtu";
    data.timestamp  = QDateTime::currentDateTime();
    data.runningStatus = 1; /* 在线 */

    /* 将寄存器值映射到 DeviceData 字段 */
    for (const auto &reg : device.registers) {
        if (!values.contains(reg.address)) continue;
        QList<double> vals = values[reg.address];

        if (reg.name == "temperature")  data.temperature = vals.value(0, 0);
        if (reg.name == "humidity")     data.humidity    = vals.value(0, 0);
        if (reg.name == "speed")        data.motorSpeed  = vals.value(0, 0);
        if (reg.name == "current")      data.current     = vals.value(0, 0);
        if (reg.name == "voltage")      data.voltage     = vals.value(0, 0);
        data.extraData[reg.name] = vals.value(0, 0);
    }

    data.extraData["slave_id"] = slaveId;
    data.extraData["poll_count"] = m_pollCount;

    emit dataCollected(data);
}

/* ========== 设置轮询间隔 ========== */
void ModbusCollector::setPollInterval(int slaveId, int ms)
{
    if (m_devices.contains(slaveId)) {
        m_devices[slaveId].pollIntervalMs = ms;
    }
}
