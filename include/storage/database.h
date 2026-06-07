/**
 * @file    database.h
 * @brief   SQLite 数据库管理
 *
 * 功能：
 *   - 建表与迁移
 *   - 设备运行数据批量写入
 *   - 历史数据查询
 *   - 断网缓存数据管理（标记与补传）
 */

#ifndef DATABASE_H
#define DATABASE_H

#include <QObject>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QDateTime>
#include <QList>
#include <QMutex>
#include <QMutexLocker>

#include "gateway_app.h"

/* 查询过滤条件 */
struct QueryFilter {
    QString     deviceId;
    QDateTime   startTime;
    QDateTime   endTime;
    int         limit;
    int         offset;
};

/* ========== 数据库管理器 ========== */
class Database : public QObject
{
    Q_OBJECT

public:
    explicit Database(const QString &dbPath, QObject *parent = nullptr);
    ~Database();

    /* 初始化（建表 + 迁移） */
    bool initialize();

    /* 写入设备数据 */
    bool insertDeviceData(const DeviceData &data);

    /* 批量写入（事务，高性能） */
    bool insertDeviceDataBatch(const QList<DeviceData> &dataList);

    /* 查询历史数据 */
    QList<DeviceData> queryData(const QueryFilter &filter);

    /* 统计查询 */
    int  getRecordCount(const QString &deviceId = QString());
    QPair<QDateTime, QDateTime> getTimeRange(const QString &deviceId);

    /* 离线缓存管理 */
    bool markAsSynced(const QList<qint64> &recordIds);
    QList<DeviceData> getUnsyncedData(int limit = 100);
    int  getUnsyncedCount();

    /* 数据清理 */
    int  deleteOldData(int retentionDays = 90);
    bool vacuum();

    /* 获取数据库路径 */
    QString databasePath() const;

signals:
    void errorOccurred(const QString &error);

private:
    bool createTables();
    bool migrate();
    DeviceData rowToDeviceData(const QSqlQuery &query) const;

    QSqlDatabase m_db;
    QString      m_dbPath;
    QMutex       m_mutex;        /* 线程安全 */
};

#endif /* DATABASE_H */
