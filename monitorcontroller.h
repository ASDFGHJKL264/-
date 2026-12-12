#pragma once
#include <QObject>
#include <QPointer>
#include <QVariantMap>

class MonitorService;

// 界面能调的业务命令都从这里走；真正的状态和 SQL 在业务线程里。
class MonitorController final : public QObject
{
    Q_OBJECT
public:
    explicit MonitorController(MonitorService *service, QObject *parent = nullptr); // 绑定后台服务
    void configure(const QVariantList &rules);        // 保存区域规则
    void reloadRecords();                             // 刷新报警和任务
    void browseAlarms(int direction, int filter = -1); // 报警翻页或换筛选
    void filterAlarmHistory(int zone, const QString &from, const QString &to); // 按区域和时间筛报警
    void browseTasks(int direction);                  // 任务翻页
    void acknowledge(qint64 id, const QString &operatorName, const QString &note); // 确认报警
    void startTask(const QString &name, const QList<int> &zones, int intervalMs); // 开始任务
    void finishTask();                                // 结束任务
    void report(qint64 taskId);                       // 导出报告
    void deactivate();                                // 断开信号，窗口关闭时用
signals:
    void viewReady(const QVariantMap &view);          // 整页数据
    void statusReady(int zone, const QString &name, const QString &state, bool dataValid); // 单区状态
    void taskChanged(bool active, const QString &name); // 任务变化
    void configurationLocked(bool locked);            // 规则锁定
    void reportReady(const QString &csv);             // 报告内容
    void logMessage(const QString &message, bool warning); // 业务日志
private:
    QPointer<MonitorService> m_service;               // 不拥有服务，只转发
};
