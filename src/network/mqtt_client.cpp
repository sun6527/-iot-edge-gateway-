/**
 * @file    mqtt_client.cpp
 * @brief   MQTT 客户端实现
 *
 * 基于 Qt MQTT 模块，实现：
 *   - 指数退避自动重连
 *   - Keep Alive 心跳
 *   - 遗嘱消息 (LWT)
 *   - 离线消息缓存
 */

#include "network/mqtt_client.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QMqttTopicFilter>
#include <QSslConfiguration>
#include <QDebug>
#include <QMutexLocker>

/* ========== 构造与析构 ========== */
MqttClient::MqttClient(const QString &broker, int port,
                       const QString &clientId, bool tls,
                       QObject *parent)
    : QObject(parent)
    , m_broker(broker)
    , m_port(port)
    , m_clientId(clientId)
    , m_tls(tls)
    , m_reconnectTimer(new QTimer(this))
    , m_reconnectDelayMs(MQTT_RECONNECT_BASE_MS)
    , m_reconnectAttempts(0)
    , m_keepAliveTimer(new QTimer(this))
    , m_intentionalDisconnect(false)
{
    m_client = new QMqttClient(this);
    m_client->setHostname(broker);
    m_client->setPort(port);
    m_client->setClientId(clientId);
    m_client->setKeepAlive(60);

    /* TLS 配置 */
    if (m_tls) {
        QSslConfiguration sslConfig = QSslConfiguration::defaultConfiguration();
        sslConfig.setPeerVerifyMode(QSslSocket::VerifyPeer);
        m_client->setSslConfiguration(sslConfig);
    }

    /* 连接信号 */
    connect(m_client, &QMqttClient::connected,
            this, &MqttClient::onConnected);
    connect(m_client, &QMqttClient::disconnected,
            this, &MqttClient::onDisconnected);
    connect(m_client, &QMqttClient::messageReceived,
            this, &MqttClient::onMessageReceived);
    connect(m_client, &QMqttClient::stateChanged,
            this, &MqttClient::onStateChanged);
    connect(m_client, &QMqttClient::errorChanged,
            this, &MqttClient::onError);

    /* 重连定时器 */
    m_reconnectTimer->setSingleShot(true);
    connect(m_reconnectTimer, &QTimer::timeout,
            this, &MqttClient::attemptReconnect);

    /* Keep Alive 定时器 */
    m_keepAliveTimer->setInterval(15000); /* 每 15s 检查一次 */
    connect(m_keepAliveTimer, &QTimer::timeout,
            this, &MqttClient::sendKeepAlive);
}

MqttClient::~MqttClient()
{
    m_intentionalDisconnect = true;
    m_reconnectTimer->stop();
    m_keepAliveTimer->stop();
    if (m_client->state() == QMqttClient::Connected) {
        m_client->disconnectFromHost();
    }
}

/* ========== 连接管理 ========== */
void MqttClient::connectToBroker()
{
    m_intentionalDisconnect = false;

    qInfo() << "[MQTT] Connecting to" << m_broker << m_port
            << "clientId=" << m_clientId;

    if (m_tls) {
        m_client->connectToHostEncrypted();
    } else {
        m_client->connectToHost();
    }
}

void MqttClient::disconnectFromBroker()
{
    m_intentionalDisconnect = true;
    m_reconnectTimer->stop();
    m_keepAliveTimer->stop();

    qInfo() << "[MQTT] Disconnecting...";
    m_client->disconnectFromHost();
}

bool MqttClient::isConnected() const
{
    return m_client->state() == QMqttClient::Connected;
}

/* ========== 认证 ========== */
void MqttClient::setCredentials(const QString &username, const QString &password)
{
    m_username = username;
    m_password = password;
    m_client->setUsername(username);
    m_client->setPassword(password);
}

/* ========== 遗嘱消息 ========== */
void MqttClient::setWillMessage(const QString &topic, const QByteArray &payload,
                                 uint8_t qos, bool retain)
{
    m_client->setWillTopic(topic);
    m_client->setWillMessage(payload);
    m_client->setWillQoS(qos);
    m_client->setWillRetain(retain);

    qInfo() << "[MQTT] Will message set on topic:" << topic;
}

/* ========== 发布 ========== */
bool MqttClient::publish(const QString &topic, const QByteArray &payload,
                          uint8_t qos, bool retain)
{
    if (!isConnected()) {
        /* 离线缓存 */
        cacheMessage(topic, payload, qos);
        return false;
    }

    bool ok = m_client->publish(QMqttTopicName(topic), payload, qos, retain);
    if (!ok) {
        qWarning() << "[MQTT] Publish failed on topic:" << topic;
    }
    return ok;
}

/* ========== 订阅 ========== */
bool MqttClient::subscribe(const QString &topic, uint8_t qos)
{
    if (!isConnected()) return false;

    auto sub = m_client->subscribe(QMqttTopicFilter(topic), qos);
    if (!sub) {
        qWarning() << "[MQTT] Subscribe failed on topic:" << topic;
        return false;
    }
    qInfo() << "[MQTT] Subscribed to:" << topic;
    return true;
}

/* ========== 发布设备数据 ========== */
bool MqttClient::publishDeviceData(const DeviceData &data)
{
    QJsonDocument doc(data.toJson());
    QString topic = QString(TOPIC_DATA_REPORT).replace("{id}", m_clientId);
    return publish(topic, doc.toJson(QJsonDocument::Compact), 1);
}

/* ========== 发布网关状态 ========== */
bool MqttClient::publishGatewayStatus(const QString &status)
{
    QJsonObject obj;
    obj["client_id"] = m_clientId;
    obj["status"] = status;
    obj["timestamp"] = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
    QJsonDocument doc(obj);

    QString topic = QString(TOPIC_STATUS).replace("{id}", m_clientId);
    return publish(topic, doc.toJson(QJsonDocument::Compact), 1, true);
}

/* ========== 离线缓存 ========== */
void MqttClient::cacheMessage(const QString &topic, const QByteArray &payload, uint8_t qos)
{
    if (m_cachedMessages.size() >= 10000) {
        m_cachedMessages.dequeue(); /* 丢弃最旧的 */
    }
    m_cachedMessages.enqueue(qMakePair(topic, qMakePair(payload, qos)));
}

int MqttClient::cachedMessageCount() const
{
    return m_cachedMessages.size();
}

/* ========== 连接回调 ========== */
void MqttClient::onConnected()
{
    qInfo() << "[MQTT] Connected to" << m_broker;

    m_reconnectAttempts = 0;
    m_reconnectDelayMs = MQTT_RECONNECT_BASE_MS;
    m_reconnectTimer->stop();

    m_keepAliveTimer->start();

    /* 补发缓存消息 */
    flushCachedMessages();

    /* 发布上线状态 */
    publishGatewayStatus("online");

    emit connected();
}

void MqttClient::onDisconnected()
{
    qInfo() << "[MQTT] Disconnected";

    m_keepAliveTimer->stop();

    /* 非主动断开 → 自动重连 */
    if (!m_intentionalDisconnect) {
        m_reconnectTimer->start(m_reconnectDelayMs);
    }

    emit disconnected();
}

/* ========== 消息接收 ========== */
void MqttClient::onMessageReceived(const QByteArray &msg, const QMqttTopicName &topic)
{
    QString topicStr = topic.name();
    qDebug() << "[MQTT] Message:" << topicStr;

    emit messageReceived(topicStr, msg);

    /* 解析指令话题 */
    if (topicStr.contains("/cmd/request")) {
        QJsonDocument doc = QJsonDocument::fromJson(msg);
        if (!doc.isNull()) {
            /* 提取设备 ID */
            QString deviceId = topicStr.section('/', 1, 1);
            emit commandReceived(deviceId, doc.object());
        }
    }
}

/* ========== 状态变化 ========== */
void MqttClient::onStateChanged()
{
    emit connectionStateChanged(m_client->state());
}

/* ========== 错误处理 ========== */
void MqttClient::onError(QMqttClient::ClientError error)
{
    QString errStr;
    switch (error) {
    case QMqttClient::NoError:              return;
    case QMqttClient::InvalidProtocolVersion: errStr = "Invalid protocol version"; break;
    case QMqttClient::IdRejected:            errStr = "Client ID rejected"; break;
    case QMqttClient::ServerUnavailable:     errStr = "Server unavailable"; break;
    case QMqttClient::BadUsernameOrPassword: errStr = "Bad credentials"; break;
    case QMqttClient::NotAuthorized:         errStr = "Not authorized"; break;
    case QMqttClient::TransportInvalid:      errStr = "Transport error"; break;
    case QMqttClient::Mqtt5Specific:         errStr = "MQTT 5 specific error"; break;
    default:                                  errStr = "Unknown error"; break;
    }

    qWarning() << "[MQTT] Error:" << errStr;
    emit errorOccurred(errStr);
}

/* ========== 重连（指数退避） ========== */
void MqttClient::attemptReconnect()
{
    if (m_intentionalDisconnect) return;
    if (isConnected()) return;

    m_reconnectAttempts++;
    qInfo() << "[MQTT] Reconnect attempt #" << m_reconnectAttempts
            << "delay=" << m_reconnectDelayMs << "ms";

    connectToBroker();

    /* 指数退避 */
    m_reconnectDelayMs = qMin(m_reconnectDelayMs * MQTT_RECONNECT_MULTIPLIER,
                              MQTT_RECONNECT_MAX_MS);
}

/* ========== Keep Alive ========== */
void MqttClient::sendKeepAlive()
{
    if (!isConnected()) {
        m_keepAliveTimer->stop();
        return;
    }

    /* Qt MQTT 自动处理 PINGREQ/PINGRESP */
    /* 这里做额外的连接健康检查 */
    if (m_client->state() != QMqttClient::Connected) {
        qWarning() << "[MQTT] Keep alive check failed, reconnecting...";
        m_keepAliveTimer->stop();
        emit disconnected();
        onDisconnected();
    }
}

/* ========== 冲洗缓存 ========== */
void MqttClient::flushCachedMessages()
{
    int count = m_cachedMessages.size();
    if (count == 0) return;

    qInfo() << "[MQTT] Flushing" << count << "cached messages";

    int sent = 0;
    while (!m_cachedMessages.isEmpty()) {
        auto msg = m_cachedMessages.dequeue();
        if (publish(msg.first, msg.second.first, msg.second.second)) {
            sent++;
        } else {
            /* 发送失败，放回队列 */
            m_cachedMessages.prepend(msg);
            break;
        }
    }

    qInfo() << "[MQTT] Flushed" << sent << "/" << count << "messages";
}
