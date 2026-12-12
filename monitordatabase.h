#pragma once

#include <QLockFile>
#include <QSqlDatabase>
#include <QString>
#include <QVariantList>
#include <functional>
#include <memory>
#include <optional>

// 业务工作线程中的唯一连接。只封装连接、SQL、事务和错误，不处理报警/任务状态。
// 本类不创建线程；所有调用和析构都应发生在打开连接的同一线程。
class MonitorDatabase final
{
public:
    using LogHandler = std::function<void(const QString &, bool)>;

    explicit MonitorDatabase(LogHandler log);
    ~MonitorDatabase();

    MonitorDatabase(const MonitorDatabase &) = delete;
    MonitorDatabase &operator=(const MonitorDatabase &) = delete;

    bool open(const QString &path);
    void close();
    bool execute(const QString &sql, const QVariantList &args = {},
                 qint64 *affectedRows = nullptr);
    // nullopt 表示查询失败，空列表表示查询成功但没有匹配记录。
    std::optional<QVariantList> rows(const QString &sql, const QVariantList &args = {});
    bool beginTransaction();
    bool commitTransaction();
    void rollback();
    const QString &error() const { return m_error; }
    void fail(const QString &context) const;

private:
    LogHandler m_log;
    QSqlDatabase m_database;
    QString m_connectionName;
    QString m_error;
    std::unique_ptr<QLockFile> m_lock;
};
