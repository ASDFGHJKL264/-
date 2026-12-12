#include "monitorcontroller.h"
#include "monitorservice.h"

// 绑定后台服务，转发信号
MonitorController::MonitorController(MonitorService *service, QObject *parent)
    : QObject(parent), m_service(service)
{
    Q_ASSERT(service);
    connect(service, &MonitorService::viewReady, this, &MonitorController::viewReady);
    connect(service, &MonitorService::statusReady, this, &MonitorController::statusReady);
    connect(service, &MonitorService::taskChanged, this, &MonitorController::taskChanged);
    connect(service, &MonitorService::configurationLocked, this, &MonitorController::configurationLocked);
    connect(service, &MonitorService::reportReady, this, &MonitorController::reportReady);
    connect(service, &MonitorService::logMessage, this, &MonitorController::logMessage);
}

// 保存规则
void MonitorController::configure(const QVariantList &rules)
{
    if (auto *s = m_service.data())
        QMetaObject::invokeMethod(s, [s, rules] { s->configure(rules); });
}
// 刷新报警和任务
void MonitorController::reloadRecords()
{
    if (auto *s = m_service.data())
        QMetaObject::invokeMethod(s, [s] { s->reloadRecords(); });
}
// 报警翻页或换筛选
void MonitorController::browseAlarms(int direction, int filter)
{
    if (auto *s = m_service.data())
        QMetaObject::invokeMethod(s, [s, direction, filter] { s->browseAlarms(direction, filter); });
}
// 按区域和时间筛报警
void MonitorController::filterAlarmHistory(int zone, const QString &from, const QString &to)
{
    if (auto *s = m_service.data())
        QMetaObject::invokeMethod(s, [s, zone, from, to] { s->filterAlarmHistory(zone, from, to); });
}
// 任务翻页
void MonitorController::browseTasks(int direction)
{
    if (auto *s = m_service.data())
        QMetaObject::invokeMethod(s, [s, direction] { s->browseTasks(direction); });
}
// 确认报警
void MonitorController::acknowledge(qint64 id, const QString &operatorName, const QString &note)
{
    if (auto *s = m_service.data())
        QMetaObject::invokeMethod(s, [s, id, operatorName, note] { s->acknowledge(id, operatorName, note); });
}
// 开始监测任务
void MonitorController::startTask(const QString &name, const QList<int> &zones, int intervalMs)
{
    if (auto *s = m_service.data())
        QMetaObject::invokeMethod(s, [s, name, zones, intervalMs] { s->startTask(name, zones, intervalMs); });
}
// 结束监测任务
void MonitorController::finishTask()
{
    if (auto *s = m_service.data())
        QMetaObject::invokeMethod(s, [s] { s->finishTask(); });
}
// 导出任务报告
void MonitorController::report(qint64 taskId)
{
    if (auto *s = m_service.data())
        QMetaObject::invokeMethod(s, [s, taskId] { s->report(taskId); });
}
// 断开信号，窗口关闭时用
void MonitorController::deactivate()
{
    if (m_service) disconnect(m_service, nullptr, this, nullptr);
    m_service.clear();
}
