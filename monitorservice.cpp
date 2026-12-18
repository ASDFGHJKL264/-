#include "monitorservice.h"
#include "monitortasks.h"
#include "zonerulecodec.h"
#include "taskreport.h"
#include <QDateTime>
#include <QJsonDocument>
#include <QSet>
#include <QElapsedTimer>
#include <QScopeGuard>
#include <QThread>
#include <chrono>
#include <cmath>

namespace
{
QString utcNow()
{
    return QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
}
QString json(const QVariantMap &m)
{
    return QString::fromUtf8(QJsonDocument::fromVariant(m).toJson(QJsonDocument::Compact));
}
}
MonitorService::MonitorService(QObject *parent)
    : QObject(parent),
      m_database([this](const QString &message, bool warning) { emit logMessage(message, warning); }),
      m_records(m_database)
{
    m_tasks = new MonitorTasks(m_database, &MonitorService::monotonicMs, this);
    connect(m_tasks, &MonitorTasks::taskChanged, this, &MonitorService::taskChanged);
    connect(m_tasks, &MonitorTasks::logMessage, this, &MonitorService::logMessage);
}

// 单调毫秒，业务计时用
qint64 MonitorService::monotonicMs()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

// 抢锁、开库、建表、恢复现场
void MonitorService::initialize(const QString &path, const QVariantList &defaults)
{
    Q_ASSERT(QThread::currentThread() == thread());
    if (!m_database.open(path)) {
        emit initialized(false);
        return;
    }
    auto closeOnFailure = qScopeGuard([this] { m_database.close(); });
    if (!m_database.execute("UPDATE monitor_tasks SET status='interrupted',ended_at=? WHERE status='running'",
                 {utcNow()})) {
        m_database.fail("恢复任务失败");
        emit initialized(false);
        return;
    }
    for (int i = 0; i < 4; ++i) {
        auto stored = m_database.rows("SELECT config FROM monitor_rules WHERE zone=?", {i});
        if (!stored) {
            emit initialized(false);
            return;
        }
        auto map =
            stored->isEmpty()
                ? defaults.value(i).toMap()
                : QJsonDocument::fromJson(stored->first().toMap()["config"].toString().toUtf8())
                      .toVariant()
                      .toMap();
        auto rule = ZoneRuleCodec::decode(map);
        if (!rule.valid()) {
            rule = ZoneRule{};
            rule.name = QString("区域%1").arg(i + 1);
            emit logMessage("无效区域配置已使用默认值", true);
        }
        m_zones[i].rule = rule;
        if (!m_database.execute("INSERT OR REPLACE INTO monitor_rules(zone,config) VALUES(?,?)",
                     {i, json(ZoneRuleCodec::encode(rule))})) {
            m_database.fail("默认区域规则持久化失败");
            emit initialized(false);
            return;
        }
    }
    const auto active = m_database.rows(
        "SELECT id,zone,metric,direction FROM monitor_alarms WHERE recovered_at IS NULL AND legacy_record IS NULL");
    if (!active) {
        emit initialized(false);
        return;
    }
    for (const auto &item : *active) {
        auto r = item.toMap();
        int z = r["zone"].toInt(), metric = r["metric"].toInt();
        if (z >= 0 && z < 4 && metric >= 0 && metric < 2) {
            m_alarmIds[z * 2 + metric] = r["id"].toLongLong();
            m_zones[z].channels[metric].active = true;
            m_zones[z].channels[metric].direction = r["direction"].toInt();
        }
    }
    closeOnFailure.dismiss();
    m_ready = true;
    m_timer = new QTimer(this);
    m_timer->setInterval(1000);
    connect(m_timer, &QTimer::timeout, this, &MonitorService::tick);
    m_timer->start();
    emit initialized(true);
    emit logMessage("区域监控业务与异步存储已启用", false);
    refresh();
}

// 校验并保存四区规则
void MonitorService::configure(const QVariantList &rules)
{
    if (!m_ready || m_acquiring || m_tasks->active()) {
        emit logMessage("请结束任务并断开采集后修改区域规则", true);
        return;
    }
    if (rules.size() != 4)
        return;
    std::array<ZoneRule, 4> proposed;
    QSet<QString> names;
    for (int i = 0; i < 4; ++i) {
        proposed[i] = ZoneRuleCodec::decode(rules[i].toMap());
        if (!proposed[i].valid() || names.contains(proposed[i].name)) {
            emit logMessage("区域名称不可重复，阈值/回差/时间参数必须有效", true);
            return;
        }
        names.insert(proposed[i].name);
        if (m_zones[i].channels[0].active || m_zones[i].channels[1].active) {
            if (ZoneRuleCodec::encode(proposed[i]) != ZoneRuleCodec::encode(m_zones[i].rule)) {
                emit logMessage("存在未恢复报警的区域不能修改规则", true);
                return;
            }
        }
    }
    if (!m_database.beginTransaction()) {
        m_database.fail("保存规则失败");
        return;
    }
    bool ok = true;
    for (int i = 0; i < 4; ++i)
        ok = ok && m_database.execute("INSERT OR REPLACE INTO monitor_rules(zone,config) VALUES(?,?)",
                           {i, json(ZoneRuleCodec::encode(proposed[i]))});
    ok = ok && m_database.execute("INSERT INTO monitor_actions(time,kind,detail) VALUES(?,'configure',?)",
                       {utcNow(), QString::fromUtf8(QJsonDocument::fromVariant(rules).toJson(
                                      QJsonDocument::Compact))});
    if (!ok || !m_database.commitTransaction()) {
        m_database.rollback();
        m_database.fail("保存区域规则失败");
        return;
    }
    for (int i = 0; i < 4; ++i) {
        m_zones[i].rule = proposed[i];
        m_zones[i].invalidate();
    }
    emit logMessage("区域规则已持久化", false);
    refresh();
    tick();
}

// 采集开始或停止
void MonitorService::session(bool active, bool simulator)
{
    if (!m_ready) {
        if (active)
            emit sessionRejected();
        return;
    }
    if (active && m_tasks->active() && simulator != m_simulator) {
        emit logMessage("运行中任务不允许切换数据来源", true);
        emit sessionRejected();
        return;
    }
    if (active) {
        auto open = m_database.rows(
            "SELECT id FROM monitor_alarms WHERE recovered_at IS NULL AND legacy_record IS NULL AND simulator<>? LIMIT 1",
            {simulator});
        if (!open) {
            emit logMessage("无法核实未恢复报警，已拒绝采集，请检查数据库后重试", true);
            m_acquiring = false;
            emit sessionRejected();
            return;
        }
        if (!open->isEmpty()) {
            emit logMessage(
                "存在另一数据源的未恢复报警，采集已拒绝。请切回原数据源。", true);
            m_acquiring = false;
            emit sessionRejected();
            return;
        }
    }
    m_acquiring = active;
    if (active) {
        m_simulator = simulator;
        tick();
    } else {
        // lost 已经逐区通知界面，停止时无需再发一轮相同状态。
        for (int i = 0; i < 4; ++i)
            lost(i);
    }
    refresh();
}
// 这一路数据失效
void MonitorService::lost(int zone)
{
    if (zone < 0 || zone >= 4)
        return;
    m_zones[zone].invalidate();
    m_tasks->lost(zone, monotonicMs(), m_zones[zone].rule.staleMs);
    emit statusReady(zone, m_zones[zone].rule.name, m_zones[zone].status(), m_zones[zone].validData);
}

// 一条样本：判断、入库、统计
void MonitorService::sample(int zone, const QString &name, int slave, double t, double h,
                            qint64 mono, const QString &wall)
{
    Q_ASSERT(QThread::currentThread() == thread());
    QElapsedTimer elapsed;
    elapsed.start();
    bool saved = false;
    const auto completion = qScopeGuard([&] {
        emit sampleStored(saved, elapsed.elapsed());
    });
    if (!m_ready || zone < 0 || zone >= 4)
        return;
    if (!std::isfinite(t) || !std::isfinite(h) || t < -100 || t > 200 || h < 0 || h > 100) {
        lost(zone);
        emit logMessage("收到无效温湿度数据，未入库", true);
        return;
    }
    if (!m_acquiring || mono > monotonicMs() || mono < m_zones[zone].lastSample
        || monotonicMs() - mono > m_zones[zone].rule.staleMs) {
        lost(zone);
        return;
    }
    auto old = m_zones[zone];
    auto oldStats = m_tasks->stats();
    auto ids = m_alarmIds;
    auto transitions = m_zones[zone].sample(mono, t, h);
    m_tasks->observe(zone, mono, m_zones[zone].rule, t, h);
    if (!m_database.beginTransaction()) {
        m_zones[zone] = old;
        m_tasks->restoreStats(oldStats);
        m_database.fail("存储繁忙，样本未保存");
        lost(zone);
        return;
    }
    bool ok = m_database.execute(
        "INSERT INTO sensor_history(sample_time,sensor_index,sensor_name,slave_id,temperature,humidity,simulator) VALUES(?,?,?,?,?,?,?)",
        {wall, zone, name, slave, t, h, m_simulator});
    const auto &r = m_zones[zone].rule;
    for (const auto &change : transitions) {
        if (!ok)
            break;
        int key = zone * 2 + change.metric;
        if (change.kind == AlarmTransition::Raised) {
            ok = m_database.execute(
                "INSERT INTO monitor_alarms(zone,name,metric,direction,value,minimum,maximum,raised_at,task_id,simulator,slave_id) VALUES(?,?,?,?,?,?,?,?,?,?,?)",
                {zone, r.name, change.metric, change.direction, change.value,
                 change.metric ? r.humMin : r.tempMin, change.metric ? r.humMax : r.tempMax,
                 utcNow(), m_tasks->contains(zone) && m_tasks->active() ? QVariant(m_tasks->id()) : QVariant(),
                 m_simulator, slave});
            if (ok) {
                const auto result = m_database.rows("SELECT last_insert_rowid() AS id");
                ok = result && !result->isEmpty();
                if (ok)
                    m_alarmIds[key] = result->first().toMap()["id"].toLongLong();
            }
        } else {
            qint64 affected = 0;
            ok = m_database.execute(
                "UPDATE monitor_alarms SET recovered_at=? WHERE id=? AND recovered_at IS NULL",
                {utcNow(), m_alarmIds[key]}, &affected) && affected == 1;
            m_alarmIds[key] = 0;
        }
    }
    ok = ok && m_tasks->persist();
    if (!ok || !m_database.commitTransaction()) {
        m_database.rollback();
        m_zones[zone] = old;
        m_tasks->restoreStats(oldStats);
        m_alarmIds = ids;
        m_database.fail("样本/业务事务未保存");
        lost(zone);
        return;
    }
    saved = true;
    emit statusReady(zone, m_zones[zone].rule.name, m_zones[zone].status(), m_zones[zone].validData);
    for (const auto &c : transitions)
        emit logMessage(QString("【%1】%2 %3")
                            .arg(c.kind == AlarmTransition::Raised ? "报警发生" : "报警恢复",
                                 r.name, c.metric ? "湿度" : "温度"),
                        c.kind == AlarmTransition::Raised);
    if (!transitions.isEmpty()) {
        m_records.resetAlarmsIfFirstPage();
        refresh();
    }
}

// 每秒推进失效判断
void MonitorService::tick()
{
    for (int i = 0; i < 4; ++i) {
        m_zones[i].tick(monotonicMs());
        emit statusReady(i, m_zones[i].rule.name, m_zones[i].status(), m_zones[i].validData);
    }
}

// 创建任务和规则快照；成功后才重置记录页并刷新界面
void MonitorService::startTask(const QString &name, const QList<int> &zones, int interval)
{
    if (m_tasks->start(name, zones, interval, m_ready, m_acquiring, m_simulator, m_zones)) {
        m_records.resetTasks();
        refresh();
    }
}
// 结算统计并结束任务；事务失败时继续保留运行中任务
void MonitorService::finishTask(const QString &status)
{
    if (m_tasks->finish(status)) {
        m_records.resetTasks();
        refresh();
    }
}
// 写确认人和备注；数据库组件只执行 SQL，不代替业务校验
void MonitorService::acknowledge(qint64 id, const QString &person, const QString &note)
{
    if (!m_ready || person.trimmed().isEmpty() || person.size() > 64 || note.trimmed().isEmpty() ||
        note.size() > 1000) {
        emit logMessage("请填写操作人和处理备注（最长64/1000字）", true);
        return;
    }
    qint64 affected = 0;
    if (!m_database.execute(
            "UPDATE monitor_alarms SET ack_at=?,operator=?,note=? WHERE id=? AND ack_at IS NULL AND legacy_record IS NULL",
            {utcNow(), person.trimmed(), note.trimmed(), id}, &affected)) {
        m_database.fail("确认报警失败");
        return;
    }
    emit logMessage(
        affected ? "报警已确认，确认不会解除异常状态" : "记录不存在或已经确认", false);
    refresh();
}

// 清空分页，回到第一页
void MonitorService::reloadRecords()
{
    m_records.reload();
    refresh();
}

// 报警翻页或换筛选
void MonitorService::browseAlarms(int direction, int filter)
{
    m_records.browseAlarms(direction, filter);
    refresh();
}

// 任务翻页
void MonitorService::browseTasks(int direction)
{
    m_records.browseTasks(direction);
    refresh();
}

// 按区域和时间筛报警；无效范围不改变当前筛选
void MonitorService::filterAlarmHistory(int zone, const QString &from, const QString &to)
{
    QString error;
    if (!m_records.filterAlarmHistory(zone, from, to, &error)) {
        if (!error.isEmpty())
            emit logMessage(error, true);
        return;
    }
    refresh();
}

// 重新组装界面数据：规则/采集状态归本服务，记录/分页归记录组件
void MonitorService::refresh()
{
    if (!m_ready)
        return;
    bool locked = m_tasks->active();
    for (auto id : m_alarmIds)
        locked = locked || id != 0;
    emit configurationLocked(locked);
    QVariantList rules;
    for (const auto &z : m_zones)
        rules.append(ZoneRuleCodec::encode(z.rule));
    const auto alarms = m_records.alarmRecords();
    const auto tasks = m_records.taskRecords();
    emit viewReady({{"rules", rules},
                    {"taskActive", m_tasks->active()},
                    {"acquiring", m_acquiring},
                    {"alarms", alarms.value_or(QVariantList{})},
                    {"alarmsOk", alarms.has_value()},
                    {"tasks", tasks.value_or(QVariantList{})},
                    {"tasksOk", tasks.has_value()},
                    {"alarmPage", m_records.alarmPageInfo()},
                    {"taskPage", m_records.taskPageInfo()}});
}
// 生成任务 CSV
void MonitorService::report(qint64 id)
{
    if (!m_ready)
        return;
    auto task = m_database.rows("SELECT * FROM monitor_tasks WHERE id=?", {id});
    if (!task || task->isEmpty())
        return;
    auto t = task->first().toMap();
    if (t["status"] == "running") {
        emit logMessage("请先结束任务再导出最终报告", true);
        return;
    }
    const auto zones = m_database.rows("SELECT * FROM monitor_task_zones WHERE task_id=? ORDER BY zone", {id});
    if (!zones || zones->isEmpty()) {
        emit logMessage("任务区域明细不可用，已取消导出", true);
        return;
    }
    emit reportReady(TaskReport::toCsv(t, *zones));
}
// 停任务、关库、放锁；各组件不另开线程，也不另开业务连接
void MonitorService::shutdown()
{
    Q_ASSERT(QThread::currentThread() == thread());
    if (m_timer)
        m_timer->stop();
    if (m_ready)
        finishTask("interrupted");
    m_ready = false;
    m_database.close();
}
