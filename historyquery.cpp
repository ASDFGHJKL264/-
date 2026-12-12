#include "historyquery.h"
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QSqlError>
#include <QSqlRecord>
#include <QUuid>

// 起一个只读查询线程
HistoryQuery::HistoryQuery(const QString &path, QObject *parent)
    : QObject(parent), m_worker(new QObject), m_path(path)
{
    m_worker->moveToThread(&m_thread);
    connect(&m_thread, &QThread::finished, m_worker, &QObject::deleteLater);
    m_thread.start();
}
// 等查询结束再退出线程
HistoryQuery::~HistoryQuery()
{
    QMetaObject::invokeMethod(m_worker, [] { QThread::currentThread()->quit(); });
    m_thread.wait();
}
// 在后台读一页历史
bool HistoryQuery::run(Operation operation, const QString &from, const QString &to, int sensor, int offset, Source source)
{
    if (m_busy || operation != Samples || sensor < -1 || sensor > 3 || offset < 0) return false;
    m_busy = true;
    QMetaObject::invokeMethod(m_worker, [this, path = m_path, operation, from, to, sensor, offset, source] {
        QVariantList rows;
        QString error;
        bool more = false;
        const auto name = "history-reader-" + QUuid::createUuid().toString();
        {
            auto db = QSqlDatabase::addDatabase("QSQLITE", name);
            db.setDatabaseName(path);
            db.setConnectOptions("QSQLITE_OPEN_READONLY;QSQLITE_BUSY_TIMEOUT=250");
            if (!db.open()) error = db.lastError().text();
            else {
                QSqlQuery q(db);
                // 独立只读窗口也能查询尚未迁移的旧库。
                const QString origin = db.record("sensor_history").indexOf("simulator") >= 0
                                           ? QStringLiteral("simulator") : QStringLiteral("NULL");
                QString sql = QStringLiteral(
                    "SELECT sample_time,sensor_name,slave_id,temperature,humidity,sensor_index,%1 "
                    "FROM sensor_history WHERE sample_time>=? AND sample_time<=?").arg(origin);
                if (source == Unknown)
                    sql += " AND " + origin + " IS NULL";
                else if (source != All)
                    sql += " AND " + origin + "=?";
                if (sensor >= 0) sql += " AND sensor_index=?";
                sql += " ORDER BY sample_time ASC,rowid ASC LIMIT ? OFFSET ?";
                if (!q.prepare(sql)) error = q.lastError().text();
                else {
                    q.addBindValue(from); q.addBindValue(to);
                    if (source == Hardware || source == Simulator)
                        q.addBindValue(int(source));
                    if (sensor >= 0) q.addBindValue(sensor);
                    q.addBindValue(PageSize + 1); q.addBindValue(offset);
                    if (!q.exec()) error = q.lastError().text();
                    else {
                        while (q.next()) {
                            if (rows.size() == PageSize) { more = true; break; }
                            QVariantList fields;
                            for (int i = 0; i < q.record().count(); ++i) fields.append(q.value(i));
                            rows.append(QVariant(fields));
                        }
                        if (q.lastError().isValid())
                            error = q.lastError().text();
                    }
                }
            }
        }
        QSqlDatabase::removeDatabase(name);
        QMetaObject::invokeMethod(this, [this, operation, rows, more, error] {
            m_busy = false;
            emit finished(operation, rows, more, error);
        });
    });
    return true;
}
