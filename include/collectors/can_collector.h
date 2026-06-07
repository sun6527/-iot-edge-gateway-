/**
 * @file    can_collector.h
 * @brief   CAN 总线数据采集器
 *
 * 基于 SocketCAN (Linux) 进行 CAN 2.0B 帧收发
 * 用于接入电机驱动器、编码器等 CAN 设备
 */

#ifndef CAN_COLLECTOR_H
#define CAN_COLLECTOR_H

#include <QObject>
#include <QSocketNotifier>
#include <QTimer>
#include <QMap>
#include <QCanBusDevice>
#include <QCanBusFrame>

#include "gateway_app.h"

/* CAN 帧解析规则 */
struct CanFrameRule {
    uint32_t    canId;          /* CAN ID (标准帧 11-bit 或扩展帧 29-bit) */
    uint32_t    canMask;        /* ID 掩码 */
    QString     name;           /* 规则名称 */
    QString     deviceType;     /* 设备类型 */
    int         dataMapping;    /* 数据类型映射索引 */
};

/* ========== CAN 采集器 ========== */
class CanCollector : public QObject
{
    Q_OBJECT

public:
    explicit CanCollector(const QString &interface,
                          QObject *parent = nullptr);
    ~CanCollector();

    /* 添加帧解析规则 */
    void addFrameRule(const CanFrameRule &rule);

    /* 启动/停止 */
    bool startCollection();
    void stopCollection();

    /* 发送 CAN 帧（用于控制） */
    bool sendFrame(uint32_t canId, const QByteArray &data);

    /* 状态查询 */
    bool isConnected() const;
    QString interfaceName() const;

signals:
    void dataCollected(const DeviceData &data);
    void canFrameReceived(uint32_t canId, const QByteArray &data);
    void connected();
    void disconnected();
    void errorOccurred(const QString &error);

private slots:
    void onFrameReceived();
    void onDeviceError(QCanBusDevice::CanBusError error);
    void onDeviceStateChanged(QCanBusDevice::CanBusDeviceState state);
    void checkConnection();

private:
    void parseCanFrame(const QCanBusFrame &frame);
    DeviceData extractMotorData(uint32_t canId, const QByteArray &data);
    DeviceData extractEncoderData(uint32_t canId, const QByteArray &data);
    double extractInt16LE(const QByteArray &data, int offset, double scale);

    QString                     m_interfaceName;
    QCanBusDevice              *m_canDevice;
    QList<CanFrameRule>         m_frameRules;
    QTimer                     *m_reconnectTimer;
    bool                        m_running;

    /* 统计 */
    int     m_rxFrameCount;
    int     m_txFrameCount;
    int     m_errorCount;
};

#endif /* CAN_COLLECTOR_H */
