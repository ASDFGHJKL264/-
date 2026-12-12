#include "monitorrecords.h"
#include "monitordatabase.h"

#include <QDateTime>

MonitorRecords::MonitorRecords(MonitorDatabase &database) : m_database(database)
{
}

// 前进、后退或重置分页
void MonitorRecords::movePage(RecordPage &page, int direction)
{
    if (direction == 0) {
        page = {};
    } else if (direction < 0 && page.beforeIds.size() > 1) {
        page.beforeIds.removeLast();
    } else if (direction > 0 && page.hasMore && page.lastId > 0) {
        page.beforeIds.append(page.lastId);
    }
}

// 清空分页，回到第一页
void MonitorRecords::reload()
{
    m_alarmPage = {};
    m_taskPage = {};
}

// 报警翻页或换筛选
void MonitorRecords::browseAlarms(int direction, int filter)
{
    if (filter >= 0 && filter <= 4 && filter != m_alarmFilter) {
        m_alarmFilter = filter;
        m_alarmPage = {};
    } else {
        movePage(m_alarmPage, direction);
    }
}

// 任务翻页
void MonitorRecords::browseTasks(int direction)
{
    movePage(m_taskPage, direction);
}

// 按区域和时间筛报警
bool MonitorRecords::filterAlarmHistory(int zone, const QString &from, const QString &to,
                                      QString *error)
{
    if (error)
        error->clear();
    if (zone < -1 || zone >= 4)
        return false;
    const auto start = QDateTime::fromString(from, Qt::ISODateWithMs);
    const auto end = QDateTime::fromString(to, Qt::ISODateWithMs);
    if ((!from.isEmpty() || !to.isEmpty()) &&
        (!start.isValid() || !end.isValid() || start > end)) {
        if (error)
            *error = QStringLiteral("报警查询时间范围无效");
        return false;
    }
    m_alarmZone = zone;
    m_alarmFrom = from.isEmpty() ? QString() : start.toUTC().toString(Qt::ISODateWithMs);
    m_alarmTo = to.isEmpty() ? QString() : end.toUTC().toString(Qt::ISODateWithMs);
    m_alarmPage = {};
    return true;
}

void MonitorRecords::resetTasks()
{
    m_taskPage = {};
}

void MonitorRecords::resetAlarmsIfFirstPage()
{
    if (m_alarmPage.beforeIds.size() == 1)
        m_alarmPage = {};
}

// 组装页码信息
QVariantMap MonitorRecords::pageInfo(const RecordPage &page)
{
    return {{"number", page.beforeIds.size()},
            {"hasPrevious", page.beforeIds.size() > 1},
            {"hasMore", page.hasMore},
            {"pageSize", RecordPageSize},
            {"snapshotId", page.snapshotId}};
}

QVariantMap MonitorRecords::alarmPageInfo() const
{
    auto result = pageInfo(m_alarmPage);
    result["filter"] = m_alarmFilter;
    result["pinned"] = m_pinnedAlarms;
    result["zone"] = m_alarmZone;
    result["from"] = m_alarmFrom;
    result["to"] = m_alarmTo;
    return result;
}

QVariantMap MonitorRecords::taskPageInfo() const
{
    return pageInfo(m_taskPage);
}

// 查当前页报警
std::optional<QVariantList> MonitorRecords::alarmRecords()
{
    // (zone, metric)唯一索引使正常未恢复报警最多八条，独立置顶，避免旧报警被翻页隐藏。
    QVariantList pinned;
    if (m_alarmFilter != 3 && m_alarmFilter != 4) {
        QString sql =
            "SELECT * FROM monitor_alarms WHERE recovered_at IS NULL AND legacy_record IS NULL";
        QVariantList args;
        if (m_alarmZone >= 0) {
            sql += " AND zone=?";
            args.append(m_alarmZone);
        }
        if (m_alarmFilter == 2)
            sql += " AND ack_at IS NULL";
        const auto result = m_database.rows(sql + " ORDER BY id DESC LIMIT 8", args);
        if (!result)
            return std::nullopt;
        pinned = *result;
    }
    m_pinnedAlarms = pinned.size();
    m_alarmPage.hasMore = false;
    m_alarmPage.lastId = 0;
    if (m_alarmFilter == 1)
        return pinned;
    if (m_alarmPage.snapshotId == 0) {
        const auto maximum =
            m_database.rows("SELECT COALESCE(MAX(id),0) AS id FROM monitor_alarms");
        if (!maximum || maximum->isEmpty())
            return std::nullopt;
        m_alarmPage.snapshotId = maximum->first().toMap()["id"].toLongLong();
    }
    QString sql =
        m_alarmFilter == 4
            ? "SELECT * FROM monitor_alarms WHERE legacy_record IS NOT NULL AND id<=?"
            : "SELECT * FROM monitor_alarms WHERE legacy_record IS NULL AND recovered_at IS NOT NULL AND id<=?";
    QVariantList args{m_alarmPage.snapshotId};
    if (m_alarmZone >= 0) {
        sql += " AND zone=?";
        args.append(m_alarmZone);
    }
    if (!m_alarmFrom.isEmpty()) {
        sql += " AND raised_at>=? AND raised_at<=?";
        args.append(m_alarmFrom);
        args.append(m_alarmTo);
    }
    if (m_alarmFilter == 2)
        sql += " AND ack_at IS NULL";
    else if (m_alarmFilter == 3)
        sql += " AND ack_at IS NOT NULL";
    if (m_alarmPage.beforeIds.last() > 0) {
        sql += " AND id<?";
        args.append(m_alarmPage.beforeIds.last());
    }
    sql += " ORDER BY id DESC LIMIT ?";
    args.append(RecordPageSize + 1);
    auto result = m_database.rows(sql, args);
    if (!result)
        return std::nullopt;
    auto &history = *result;
    m_alarmPage.hasMore = history.size() > RecordPageSize;
    if (m_alarmPage.hasMore)
        history.removeLast();
    if (!history.isEmpty())
        m_alarmPage.lastId = history.last().toMap()["id"].toLongLong();
    pinned.append(history);
    return pinned;
}

// 查当前页任务
std::optional<QVariantList> MonitorRecords::taskRecords()
{
    if (m_taskPage.snapshotId == 0) {
        const auto maximum =
            m_database.rows("SELECT COALESCE(MAX(id),0) AS id FROM monitor_tasks");
        if (!maximum || maximum->isEmpty())
            return std::nullopt;
        m_taskPage.snapshotId = maximum->first().toMap()["id"].toLongLong();
    }
    QString sql = "SELECT * FROM monitor_tasks WHERE id<=?";
    QVariantList args{m_taskPage.snapshotId};
    if (m_taskPage.beforeIds.last() > 0) {
        sql += " AND id<?";
        args.append(m_taskPage.beforeIds.last());
    }
    sql += " ORDER BY id DESC LIMIT ?";
    args.append(RecordPageSize + 1);
    auto result = m_database.rows(sql, args);
    if (!result)
        return std::nullopt;
    m_taskPage.hasMore = result->size() > RecordPageSize;
    if (m_taskPage.hasMore)
        result->removeLast();
    m_taskPage.lastId = result->isEmpty() ? 0 : result->last().toMap()["id"].toLongLong();
    return result;
}
