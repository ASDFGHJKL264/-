#include "monitortasks.h"
#include "monitordatabase.h"
#include "zonerulecodec.h"
#include <QDateTime>
#include <QJsonDocument>
#include <QSet>
#include <QVariant>
#include <utility>

namespace
{
QString utcNow()
{
    return QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
}

QString json(const QVariantMap &map)
{
    return QString::fromUtf8(QJsonDocument::fromVariant(map).toJson(QJsonDocument::Compact));
}
}

MonitorTasks::MonitorTasks(MonitorDatabase &database, Clock clock, QObject *parent)
    : QObject(parent), m_database(database), m_clock(std::move(clock))
{
}

// 样本事务失败时，恢复该事务开始前的整组任务统计。
void MonitorTasks::restoreStats(const Stats &stats)
{
    m_stats = stats;
}

// 只记录当前任务所包含的区域，任务开始之前的样本不能计入任务。
void MonitorTasks::observe(int zone, qint64 monotonic, const ZoneRule &rule,
                           double temperature, double humidity)
{
    if (active() && contains(zone) && monotonic >= m_started)
        m_stats[zone].observe(qMax<qint64>(0, monotonic - m_started), m_interval,
                              rule, temperature, humidity);
}

// 数据失效时结算最后一段可信观察，不清除之前已经累计的统计。
void MonitorTasks::lost(int zone, qint64 now, int staleMs)
{
    if (active() && contains(zone))
        m_stats[zone].invalidate(now - m_started, staleMs);
}

// 统计写回任务表。事务由调用者拥有，保证样本、报警和统计共同提交。
bool MonitorTasks::persist()
{
    if (!active())
        return true;
    for (int zone : m_taskZones) {
        const auto &stats = m_stats[zone];
        if (!m_database.execute(
                "UPDATE monitor_task_zones SET samples=?,slots=?,temp_min=?,temp_max=?,hum_min=?,hum_max=?,temp_exceeded_ms=?,hum_exceeded_ms=? WHERE task_id=? AND zone=?",
                {stats.samples, stats.occupiedSlots,
                 stats.samples ? QVariant(stats.tempMin) : QVariant(),
                 stats.samples ? QVariant(stats.tempMax) : QVariant(),
                 stats.samples ? QVariant(stats.humMin) : QVariant(),
                 stats.samples ? QVariant(stats.humMax) : QVariant(),
                 stats.tempExceededMs, stats.humExceededMs, m_taskId, zone}))
            return false;
    }
    return m_database.execute("UPDATE monitor_tasks SET elapsed_ms=? WHERE id=?",
                              {m_clock() - m_started, m_taskId});
}

// 创建任务和规则快照；只有数据库事务提交后才发布运行中任务。
bool MonitorTasks::start(const QString &name, const QList<int> &zones, int intervalMs,
                         bool ready, bool acquiring, bool simulator,
                         const std::array<ZoneMonitor, 4> &zoneStates)
{
    if (!ready || !acquiring || active() || zones.isEmpty() || name.trimmed().isEmpty() ||
        name.size() > 100 || intervalMs < 100 || intervalMs > 60000) {
        emit logMessage("任务未启动：请先采集、填写名称并选择区域，且只能运行一个任务", true);
        return false;
    }
    QSet<int> unique;
    for (int zone : zones) {
        if (zone < 0 || zone >= 4 || unique.contains(zone) || !zoneStates[zone].rule.monitored) {
            emit logMessage("任务区域无效或暂停监控", true);
            return false;
        }
        unique.insert(zone);
    }
    if (!m_database.beginTransaction())
        return false;
    bool ok = m_database.execute(
        "INSERT INTO monitor_tasks(name,started_at,status,simulator,interval_ms) VALUES(?,?,'running',?,?)",
        {name.trimmed(), utcNow(), simulator, intervalMs});
    qint64 taskId = 0;
    if (ok) {
        const auto result = m_database.rows("SELECT last_insert_rowid() AS id");
        if (result && !result->isEmpty())
            taskId = result->first().toMap()["id"].toLongLong();
        ok = taskId > 0;
    }
    for (int zone : zones)
        ok = ok && m_database.execute(
                       "INSERT INTO monitor_task_zones(task_id,zone,config) VALUES(?,?,?)",
                       {taskId, zone, json(ZoneRuleCodec::encode(zoneStates[zone].rule))});
    if (!ok || !m_database.commitTransaction()) {
        m_database.rollback();
        m_database.fail("启动任务失败");
        return false;
    }
    m_taskId = taskId;
    m_started = m_clock();
    m_interval = intervalMs;
    m_taskZones = zones;
    m_stats = {};
    for (int zone : zones)
        m_staleMs[zone] = zoneStates[zone].rule.staleMs;
    emit taskChanged(true, name);
    emit logMessage("监测任务已启动：" + name, false);
    return true;
}

// 结算统计并结束任务。事务失败则保留运行中任务，并恢复结算前的统计。
bool MonitorTasks::finish(const QString &status)
{
    if (!active())
        return false;
    const auto saved = m_stats;
    for (int zone : m_taskZones)
        m_stats[zone].accrue(m_clock() - m_started, m_staleMs[zone]);
    if (!m_database.beginTransaction()) {
        m_stats = saved;
        return false;
    }
    const bool ok = persist() && m_database.execute(
                                     "UPDATE monitor_tasks SET status=?,ended_at=? WHERE id=?",
                                     {status, utcNow(), m_taskId});
    if (!ok || !m_database.commitTransaction()) {
        m_database.rollback();
        m_stats = saved;
        m_database.fail("结束任务失败，请重试");
        return false;
    }
    m_taskId = 0;
    m_taskZones.clear();
    emit taskChanged(false, {});
    emit logMessage("监测任务已结束", false);
    return true;
}
