/**
 * @file    mqtt_client.h
 * @brief   MQTT 客户端 - 云端数据交互
 *
 * 功能：
 *   - QoS 0/1/2 发布与订阅
 *   - Keep Alive 心跳维护
 *   - 自动重连（指数退避算法）
 *   - Last Will Testament (LWT) 遗嘱消息
 *   - TLS/SSL 加密支持
 *   - JSON 格式数据上报/接收
 */

#ifndef MQTT_CLIENT_H
#define MQTT_CLIENT_H

#include <QObject>
#include <QMqttClient>
#include <QTimer>
#include <QJsonObject>
#include <QQueue>
#include <QPair>
#include <QDateTime>

/* 重连配置 */
#define MQTT_RECONNECT_BASE_MS     1000    /* 初始重连间隔 */
#define MQTT_RECONNECT_MAX_MS      60000   /* 最大重连间隔 */
#define MQTT_RECONNECT_MULTIPLIER  2       /* 退避倍数 */

/* 话题定义 */
#define TOPIC_DATA_REPORT   "gateway/{id}/data/report"
#define TOPIC_CMD_REQUEST   "gateway/{id}/cmd/request"
#define TOPIC_CMD_RESPONSE  "gateway/{id}/cmd/response"
#define TOPIC_STATUS        "gateway/{id}/status"
#define TOPIC_WILL          "gateway/{id}/will"

/* ========== MQTT 客户端 ========== */
class MqttClient : public QObject
{
    Q_OBJECT

public:
    explicit MqttClient(const QString &broker, int port,
                        const QString &clientId,
                        bool tls = false,
                        QObject *parent = nullptr);
    ~MqttClient();

    /* 连接/断开 */
    void connectToBroker();
    void disconnectFromBroker();
    bool isConnected() const;

    /* 设置认证 */
    void setCredentials(const QString &username, const QString &password);

    /* 设置遗嘱消息 */
    void setWillMessage(const QString &topic, const QByteArray &payload,
                        uint8_t qos = 1, bool retain = true);

    /* 发布 */
    bool publish(const QString &topic, const QByteArray &payload,
                 uint8_t qos = 1, bool retain = false);

    /* 订阅 */
    bool subscribe(const QString &topic, uint8_t qos = 1);

    /* 发布设备数据 (JSON 格式) */
    bool publishDeviceData(const DeviceData &data);

    /* 发布网关状态 */
    bool publishGatewayStatus(const QString &status);

    /* 缓存离线消息（断网时暂存） */
    void cacheMessage(const QString &topic, const QByteArray &payload, uint8_t qos);
    int  cachedMessageCount() const;

signals:
    void connected();
    void disconnected();
    void messageReceived(const QString &topic, const QByteArray &payload);
    void commandReceived(const QString &deviceId, const QJsonObject &cmd);
    void errorOccurred(const QString &error);
    void connectionStateChanged(QMqttClient::ClientState state);

private slots:
    void onConnected();
    void onDisconnected();
    void onMessageReceived(const QByteArray &msg, const QMqttTopicName &topic);
    void onStateChanged();
    void onError(QMqttClient::ClientError error);
    void attemptReconnect();
    void sendKeepAlive();
    void flushCachedMessages();

private:
    void setupWillMessage();

    QMqttClient *m_client;
    QString     m_broker;
    int         m_port;
    QString     m_clientId;
    bool        m_tls;
    QString     m_username;
    QString     m_password;

    /* 重连 */
    QTimer     *m_reconnectTimer;
    int         m_reconnectDelayMs;
    int         m_reconnectAttempts;

    /* Keep Alive */
    QTimer     *m_keepAliveTimer;

    /* 离线消息缓存 */
    QQueue<QPair<QString, QPair<QByteArray, uint8_t>>> m_cachedMessages; /* topic -> (payload, qos) */

    bool m_intentionalDisconnect;  /* 主动断开标记 */
};

#endif /* MQTT_CLIENT_H */
