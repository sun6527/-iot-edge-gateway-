/**
 * @file    database.cpp
 * @brief   SQLite 数据库管理实现
 *
 * 表结构：
 *   device_data: 设备运行数据
 *   sync_status: 数据同步状态
 *   migration:   数据库版本迁移记录
 */

#include "storage/database.h"

#include <QSqlError>
#include <QSqlRecord>
#include <QVariant>
#include <QDebug>
#include <QDir>
#include <QFileInfo>

/* ========== 构造与析构 ========== */
Database::Database(const QString &dbPath, QObject *parent)
    : QObject(parent)
    , m_dbPath(dbPath)
{
}

Database::~Database()
{
    if (m_db.isOpen()) {
        m_db.close();
    }
}

/* ========== 初始化 ========== */
bool Database::initialize()
{
    /* 确保目录存在 */
    QFileInfo fi(m_dbPath);
    QDir dir = fi.absoluteDir();
    if (!dir.exists()) {
        dir.mkpath(".");
    }

    /* 打开数据库 */
    m_db = QSqlDatabase::addDatabase("QSQLITE", "gateway_db");
    m_db.setDatabaseName(m_dbPath);

    if (!m_db.open()) {
        qCritical() << "[DB] Failed to open database:" << m_db.lastError().text();
        emit errorOccurred(m_db.lastError().text());
        return false;
    }

    /* SQLite 优化配置 */
    QSqlQuery pragma(m_db);
    pragma.exec("PRAGMA journal_mode=WAL");         /* WAL 模式提高并发 */
    pragma.exec("PRAGMA synchronous=NORMAL");        /* 平衡性能与安全 */
    pragma.exec("PRAGMA cache_size=" + QString::number(-8000)); /* 8MB 缓存 */
    pragma.exec("PRAGMA busy_timeout=5000");         /* 5s 忙等待 */
    pragma.exec("PRAGMA foreign_keys=ON");           /* 启用外键 */

    /* 建表 */
    if (!createTables()) {
        qCritical() << "[DB] Failed to create tables";
        return false;
    }

    /* 迁移 */
    if (!migrate()) {
        qCritical() << "[DB] Failed to migrate database";
        return false;
    }

    qInfo() << "[DB] Initialized:" << m_dbPath;
    return true;
}

/* ========== 建表 ========== */
bool Database::createTables()
{
    QMutexLocker locker(&m_mutex);

    QSqlQuery query(m_db);

    /* 设备数据表 */
    const QString createDeviceData = R"SQL(
        CREATE TABLE IF NOT EXISTS device_data (
            id              INTEGER PRIMARY KEY AUTOINCREMENT,
            device_id       TEXT    NOT NULL,
            device_type     TEXT    NOT NULL,
            timestamp       TEXT    NOT NULL,
            temperature     REAL,
            humidity        REAL,
            motor_speed     REAL,
            voltage         REAL,
            current         REAL,
            running_status  INTEGER DEFAULT 0,
            extra_data      TEXT,
            created_at      TEXT    DEFAULT (datetime('now'))
        )
    )SQL";

    if (!query.exec(createDeviceData)) {
        qCritical() << "[DB] Create device_data failed:" << query.lastError().text();
        emit errorOccurred(query.lastError().text());
        return false;
    }

    /* 同步状态表 */
    const QString createSyncStatus = R"SQL(
        CREATE TABLE IF NOT EXISTS sync_status (
            id          INTEGER PRIMARY KEY AUTOINCREMENT,
            record_id   INTEGER NOT NULL,
            synced      INTEGER DEFAULT 0,
            sync_time   TEXT,
            retry_count INTEGER DEFAULT 0,
            FOREIGN KEY (record_id) REFERENCES device_data(id)
        )
    )SQL";

    if (!query.exec(createSyncStatus)) {
        qCritical() << "[DB] Create sync_status failed:" << query.lastError().text();
        return false;
    }

    /* 迁移版本表 */
    const QString createMigration = R"SQL(
        CREATE TABLE IF NOT EXISTS schema_version (
            version     INTEGER PRIMARY KEY,
            applied_at  TEXT DEFAULT (datetime('now'))
        )
    )SQL";

    if (!query.exec(createMigration)) {
        qCritical() << "[DB] Create schema_version failed:" << query.lastError().text();
        return false;
    }

    /* 索引 */
    query.exec("CREATE INDEX IF NOT EXISTS idx_device_data_device_id ON device_data(device_id)");
    query.exec("CREATE INDEX IF NOT EXISTS idx_device_data_timestamp ON device_data(timestamp)");
    query.exec("CREATE INDEX IF NOT EXISTS idx_sync_status_synced ON sync_status(synced)");

    return true;
}

/* ========== 数据库迁移 ========== */
bool Database::migrate()
{
    QMutexLocker locker(&m_mutex);

    QSqlQuery query(m_db);
    query.exec("SELECT MAX(version) FROM schema_version");
    int currentVersion = 0;
    if (query.next()) {
        currentVersion = query.value(0).toInt();
    }

    /* 迁移 v1 → v2: 添加 running_status 字段（首次创建已包含） */
    if (currentVersion < 1) {
        query.exec("INSERT OR REPLACE INTO schema_version (version) VALUES (1)");
        currentVersion = 1;
    }

    /* 后续迁移在此添加... */

    qInfo() << "[DB] Schema version:" << currentVersion;
    return true;
}

/* ========== 写入数据 ========== */
bool Database::insertDeviceData(const DeviceData &data)
{
    QMutexLocker locker(&m_mutex);

    QSqlQuery query(m_db);
    query.prepare(R"SQL(
        INSERT INTO device_data (device_id, device_type, timestamp,
                                 temperature, humidity, motor_speed,
                                 voltage, current, running_status, extra_data)
        VALUES (:device_id, :device_type, :timestamp,
                :temperature, :humidity, :motor_speed,
                :voltage, :current, :running_status, :extra_data)
    )SQL");

    query.bindValue(":device_id",      data.deviceId);
    query.bindValue(":device_type",    data.deviceType);
    query.bindValue(":timestamp",      data.timestamp.toString(Qt::ISODate));
    query.bindValue(":temperature",    data.temperature);
    query.bindValue(":humidity",       data.humidity);
    query.bindValue(":motor_speed",    data.motorSpeed);
    query.bindValue(":voltage",        data.voltage);
    query.bindValue(":current",        data.current);
    query.bindValue(":running_status", data.runningStatus);

    QJsonDocument doc(data.extraData);
    query.bindValue(":extra_data", QString(doc.toJson(QJsonDocument::Compact)));

    if (!query.exec()) {
        qWarning() << "[DB] Insert failed:" << query.lastError().text();
        emit errorOccurred(query.lastError().text());
        return false;
    }

    /* 记录同步状态（未同步） */
    qint64 recordId = query.lastInsertId().toLongLong();
    QSqlQuery syncQuery(m_db);
    syncQuery.prepare("INSERT INTO sync_status (record_id, synced) VALUES (:id, 0)");
    syncQuery.bindValue(":id", recordId);
    syncQuery.exec();

    return true;
}

/* ========== 批量写入 ========== */
bool Database::insertDeviceDataBatch(const QList<DeviceData> &dataList)
{
    if (dataList.isEmpty()) return true;

    QMutexLocker locker(&m_mutex);

    m_db.transaction();

    for (const auto &data : dataList) {
        if (!insertDeviceData(data)) {
            m_db.rollback();
            return false;
        }
    }

    m_db.commit();
    return true;
}

/* ========== 查询数据 ========== */
QList<DeviceData> Database::queryData(const QueryFilter &filter)
{
    QMutexLocker locker(&m_mutex);

    QList<DeviceData> results;
    QString sql = "SELECT * FROM device_data WHERE 1=1";
    QVariantMap bindings;

    if (!filter.deviceId.isEmpty()) {
        sql += " AND device_id = :device_id";
        bindings[":device_id"] = filter.deviceId;
    }
    if (filter.startTime.isValid()) {
        sql += " AND timestamp >= :start_time";
        bindings[":start_time"] = filter.startTime.toString(Qt::ISODate);
    }
    if (filter.endTime.isValid()) {
        sql += " AND timestamp <= :end_time";
        bindings[":end_time"] = filter.endTime.toString(Qt::ISODate);
    }

    sql += " ORDER BY timestamp DESC";

    if (filter.limit > 0) {
        sql += " LIMIT :limit";
        bindings[":limit"] = filter.limit;
    }
    if (filter.offset > 0) {
        sql += " OFFSET :offset";
        bindings[":offset"] = filter.offset;
    }

    QSqlQuery query(m_db);
    query.prepare(sql);
    for (auto it = bindings.begin(); it != bindings.end(); ++it) {
        query.bindValue(it.key(), it.value());
    }

    if (query.exec()) {
        while (query.next()) {
            results.append(rowToDeviceData(query));
        }
    } else {
        qWarning() << "[DB] Query failed:" << query.lastError().text();
        emit errorOccurred(query.lastError().text());
    }

    return results;
}

/* ========== 未同步数据 ========== */
QList<DeviceData> Database::getUnsyncedData(int limit)
{
    QMutexLocker locker(&m_mutex);

    QList<DeviceData> results;
    QSqlQuery query(m_db);
    query.prepare(R"SQL(
        SELECT d.* FROM device_data d
        INNER JOIN sync_status s ON d.id = s.record_id
        WHERE s.synced = 0
        ORDER BY d.timestamp ASC
        LIMIT :limit
    )SQL");
    query.bindValue(":limit", limit);

    if (query.exec()) {
        while (query.next()) {
            results.append(rowToDeviceData(query));
        }

        /* 标记为已同步 */
        QList<qint64> ids;
        for (const auto &d : results) {
            ids.append(d.extraData.value("_db_id").toLongLong());
        }
        markAsSynced(ids);
    }

    return results;
}

int Database::getUnsyncedCount()
{
    QMutexLocker locker(&m_mutex);

    QSqlQuery query(m_db);
    query.exec("SELECT COUNT(*) FROM sync_status WHERE synced = 0");
    if (query.next()) return query.value(0).toInt();
    return 0;
}

/* ========== 标记已同步 ========== */
bool Database::markAsSynced(const QList<qint64> &recordIds)
{
    if (recordIds.isEmpty()) return true;

    QMutexLocker locker(&m_mutex);

    QStringList placeholders;
    for (int i = 0; i < recordIds.size(); i++) {
        placeholders << "?";
    }

    QSqlQuery query(m_db);
    query.prepare(QString(
        "UPDATE sync_status SET synced = 1, sync_time = datetime('now') "
        "WHERE record_id IN (%1)"
    ).arg(placeholders.join(",")));

    for (auto id : recordIds) {
        query.addBindValue(id);
    }

    return query.exec();
}

/* ========== 统计 ========== */
int Database::getRecordCount(const QString &deviceId)
{
    QMutexLocker locker(&m_mutex);

    QString sql = "SELECT COUNT(*) FROM device_data";
    if (!deviceId.isEmpty()) {
        sql += " WHERE device_id = '" + deviceId + "'";
    }

    QSqlQuery query(m_db);
    if (query.exec(sql) && query.next()) {
        return query.value(0).toInt();
    }
    return 0;
}

QPair<QDateTime, QDateTime> Database::getTimeRange(const QString &deviceId)
{
    QMutexLocker locker(&m_mutex);

    QString sql = "SELECT MIN(timestamp), MAX(timestamp) FROM device_data";
    if (!deviceId.isEmpty()) {
        sql += " WHERE device_id = :device_id";
    }

    QSqlQuery query(m_db);
    query.prepare(sql);
    if (!deviceId.isEmpty()) query.bindValue(":device_id", deviceId);

    if (query.exec() && query.next()) {
        QDateTime min = QDateTime::fromString(query.value(0).toString(), Qt::ISODate);
        QDateTime max = QDateTime::fromString(query.value(1).toString(), Qt::ISODate);
        return qMakePair(min, max);
    }
    return qMakePair(QDateTime(), QDateTime());
}

/* ========== 数据清理 ========== */
int Database::deleteOldData(int retentionDays)
{
    QMutexLocker locker(&m_mutex);

    QString cutoff = QDateTime::currentDateTime().addDays(-retentionDays).toString(Qt::ISODate);

    m_db.transaction();

    /* 先删同步状态 */
    QSqlQuery query(m_db);
    query.prepare("DELETE FROM sync_status WHERE record_id IN "
                  "(SELECT id FROM device_data WHERE timestamp < :cutoff)");
    query.bindValue(":cutoff", cutoff);
    query.exec();

    /* 删数据 */
    query.prepare("DELETE FROM device_data WHERE timestamp < :cutoff");
    query.bindValue(":cutoff", cutoff);

    if (!query.exec()) {
        m_db.rollback();
        return 0;
    }

    int deleted = query.numRowsAffected();
    m_db.commit();

    qInfo() << "[DB] Deleted" << deleted << "old records (retention=" << retentionDays << "days)";
    return deleted;
}

bool Database::vacuum()
{
    QMutexLocker locker(&m_mutex);

    QSqlQuery query(m_db);
    if (!query.exec("VACUUM")) {
        qWarning() << "[DB] VACUUM failed:" << query.lastError().text();
        return false;
    }

    qInfo() << "[DB] VACUUM complete";
    return true;
}

QString Database::databasePath() const
{
    return m_dbPath;
}

/* ========== 行转换为结构体 ========== */
DeviceData Database::rowToDeviceData(const QSqlQuery &query) const
{
    DeviceData d;
    d.deviceId      = query.value("device_id").toString();
    d.deviceType    = query.value("device_type").toString();
    d.timestamp     = QDateTime::fromString(query.value("timestamp").toString(), Qt::ISODate);
    d.temperature   = query.value("temperature").toDouble();
    d.humidity      = query.value("humidity").toDouble();
    d.motorSpeed    = query.value("motor_speed").toDouble();
    d.voltage       = query.value("voltage").toDouble();
    d.current       = query.value("current").toDouble();
    d.runningStatus = query.value("running_status").toInt();

    /* extra_data JSON 解析 */
    QJsonDocument doc = QJsonDocument::fromJson(query.value("extra_data").toString().toUtf8());
    if (!doc.isNull()) {
        d.extraData = doc.object();
    }
    d.extraData["_db_id"] = query.value("id").toLongLong();

    return d;
}
