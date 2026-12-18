#include "monitorcontroller.h"
#include "monitorservice.h"

// 绑定后台服务，转发信号
MonitorController::MonitorController(MonitorService *service, QObject *parent)
    : QObject(parent), m_service(service)
{
    Q_ASSERT(service);
    connect(this, &MonitorController::configure, service, &MonitorService::configure);
    connect(this, &MonitorController::reloadRecords, service, &MonitorService::reloadRecords);
    connect(this, &MonitorController::browseAlarms, service, &MonitorService::browseAlarms);
    connect(this, &MonitorController::filterAlarmHistory, service, &MonitorService::filterAlarmHistory);
    connect(this, &MonitorController::browseTasks, service, &MonitorService::browseTasks);
    connect(this, &MonitorController::acknowledge, service, &MonitorService::acknowledge);
    connect(this, &MonitorController::startTask, service, &MonitorService::startTask);
    connect(this, &MonitorController::finishTask, service, [service] { service->finishTask(); });
    connect(this, &MonitorController::report, service, &MonitorService::report);

    connect(service, &MonitorService::viewReady, this, &MonitorController::viewReady);
    connect(service, &MonitorService::statusReady, this, &MonitorController::statusReady);
    connect(service, &MonitorService::taskChanged, this, &MonitorController::taskChanged);
    connect(service, &MonitorService::configurationLocked, this, &MonitorController::configurationLocked);
    connect(service, &MonitorService::reportReady, this, &MonitorController::reportReady);
    connect(service, &MonitorService::logMessage, this, &MonitorController::logMessage);
}

void MonitorController::deactivate()
{
    if (!m_service)
        return;
    disconnect(this, nullptr, m_service, nullptr);
    disconnect(m_service, nullptr, this, nullptr);
    m_service.clear();
}
