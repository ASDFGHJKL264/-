#include "monitordatabase.h"
#include "databasebootstrap.h"

#include <QDir>
#include <QFileInfo>
#include <QSqlError>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QUuid>
#include <QVariantMap>
#include <utility>

MonitorDatabase::MonitorDatabase(LogHandler log) : m_log(std::move(log))
{
}

MonitorDatabase::~MonitorDatabase()
{
    close();
}

bool MonitorDatabase::open(const QString &path)
{
    close();
    m_error.clear();
    if (!QDir().mkpath(QFileInfo(path).absolutePath())) {
        m_error = "无法创建数据库目录";
        fail("初始化失败");
        return false;
    }
    m_lock = std::make_unique<QLockFile>(path + ".monitor.lock");
    m_lock->setStaleLockTime(0);
    if (!m_lock->tryLock()) {
        m_error = "另一实例正在使用业务数据库，当前业务模块未启动";
        if (m_log)
            m_log(m_error, true);
        close();
        return false;
    }

    // 历史表迁移和保留期清理也必须在实例锁内进行。
    {
        DatabaseBootstrap schema(path);
        if (!schema.initialize(&m_error)) {
            fail("数据库初始化失败");
            close();
            return false;
        }
        if (!schema.cleanupOldData(30, &m_error))
            fail("旧历史清理失败");
    }
    m_connectionName = "monitor-business-" + QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_database = QSqlDatabase::addDatabase("QSQLITE", m_connectionName);
    m_database.setDatabaseName(path);
    m_database.setConnectOptions("QSQLITE_BUSY_TIMEOUT=250");
    if (!m_database.open()) {
        m_error = m_database.lastError().text();
        fail("业务数据库打开失败");
        close();
        return false;
    }
    if (!execute("PRAGMA journal_mode=WAL") || !execute("PRAGMA foreign_keys=ON")) {
        fail("数据库参数初始化失败");
        close();
        return false;
    }
    if (!DatabaseBootstrap::initializeMonitoring(m_database, &m_error)) {
        fail("业务表初始化或旧版报警迁移失败，原记录已保留");
        close();
        return false;
    }
    return true;
}

void MonitorDatabase::close()
{
    if (m_database.isValid())
        m_database.close();
    // removeDatabase 前先释放本类持有的句柄，避免连接仍被引用。
    m_database = QSqlDatabase();
    if (!m_connectionName.isEmpty()) {
        QSqlDatabase::removeDatabase(m_connectionName);
        m_connectionName.clear();
    }
    m_lock.reset();
}

bool MonitorDatabase::execute(const QString &sql, const QVariantList &args, qint64 *affectedRows)
{
    if (affectedRows)
        *affectedRows = 0;
    if (!m_database.isOpen()) {
        m_error = "业务数据库尚未打开";
        return false;
    }
    QSqlQuery query(m_database);
    if (!query.prepare(sql)) {
        m_error = query.lastError().text();
        return false;
    }
    for (const auto &arg : args)
        query.addBindValue(arg);
    if (!query.exec()) {
        m_error = query.lastError().text();
        return false;
    }
    if (affectedRows)
        *affectedRows = query.numRowsAffected();
    return true;
}

std::optional<QVariantList> MonitorDatabase::rows(const QString &sql, const QVariantList &args)
{
    QVariantList result;
    if (!m_database.isOpen()) {
        m_error = "业务数据库尚未打开";
        fail("查询失败");
        return std::nullopt;
    }
    QSqlQuery query(m_database);
    if (!query.prepare(sql)) {
        m_error = query.lastError().text();
        fail("查询失败");
        return std::nullopt;
    }
    for (const auto &arg : args)
        query.addBindValue(arg);
    if (!query.exec()) {
        m_error = query.lastError().text();
        fail("查询失败");
        return std::nullopt;
    }
    const auto record = query.record();
    while (query.next()) {
        QVariantMap row;
        for (int column = 0; column < record.count(); ++column)
            row[record.fieldName(column)] = query.value(column);
        result.append(row);
    }
    if (query.lastError().isValid()) {
        m_error = query.lastError().text();
        fail("读取查询结果失败");
        return std::nullopt;
    }
    return result;
}

bool MonitorDatabase::beginTransaction()
{
    if (m_database.isOpen() && m_database.transaction())
        return true;
    m_error = m_database.isOpen() ? m_database.lastError().text() : "业务数据库尚未打开";
    fail("数据库事务未开始");
    return false;
}

bool MonitorDatabase::commitTransaction()
{
    if (m_database.isOpen() && m_database.commit())
        return true;
    m_error = m_database.isOpen() ? m_database.lastError().text() : "业务数据库尚未打开";
    return false;
}

void MonitorDatabase::rollback()
{
    // 保留之前 SQL/提交失败的错误，让调用方的 fail(context) 报出真正原因。
    if (m_database.isOpen())
        m_database.rollback();
}

void MonitorDatabase::fail(const QString &context) const
{
    if (m_log)
        m_log(context + "：" + m_error, true);
}
