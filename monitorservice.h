#pragma once
#include "monitorcore.h"
#include "monitordatabase.h"
#include "monitorrecords.h"
#include <QObject>
#include <QVariantMap>
#include <QTimer>

class MonitorTasks;

// 工作线程中的业务入口：协调规则、采样和报警；数据库、分页和任务分别委托专门组件。
// 所有组件仍在同一工作线程，采样、报警与任务统计共用同一个数据库事务。
class MonitorService final : public QObject
{
    Q_OBJECT
  public:
    explicit MonitorService(QObject *parent = nullptr);
    static qint64 monotonicMs();                 // 单调毫秒，业务计时用它
    void initialize(const QString &path, const QVariantList &defaults); // 抢锁、开库、建表、恢复现场
    void configure(const QVariantList &rules);   // 保存四区规则
    void session(bool active, bool simulator);   // 采集开始或停止
    void sample(int zone, const QString &sensorName, int slaveId, double t, double h,
                qint64 monotonic, const QString &wallTime); // 一条样本入库
    void lost(int zone);                         // 这一路数据失效
    void startTask(const QString &name, const QList<int> &zones, int intervalMs); // 开始监测任务
    void finishTask(const QString &status = QStringLiteral("completed")); // 结束任务并落统计
    void acknowledge(qint64 alarmId, const QString &operatorName, const QString &note); // 确认报警
    void refresh();                              // 重新组装界面数据
    void reloadRecords();                        // 清空分页，回到第一页
    void browseAlarms(int direction, int filter = -1); // 报警翻页或换筛选
    void filterAlarmHistory(int zone, const QString &from = {}, const QString &to = {}); // 按区域和时间筛报警
    void browseTasks(int direction);             // 任务翻页
    void report(qint64 taskId);                  // 生成任务 CSV
    void shutdown();                             // 停任务、关库、放锁
  signals:
    void viewReady(const QVariantMap &view);     // 整页视图数据
    void statusReady(int zone, const QString &name, const QString &state, bool dataValid); // 单区状态文字
    void taskChanged(bool active, const QString &name); // 任务开始或结束
    void logMessage(const QString &text, bool warning); // 业务日志
    void sampleProcessed();                      // 一条样本处理完（归还额度）
    void sampleStored(bool saved, qint64 elapsedMs); // 存储结果和耗时
    void sessionRejected();                      // 业务层拒绝这次采集
    void reportReady(const QString &csv);        // 报告内容
    void initialized(bool ok);                   // 初始化结果
    void configurationLocked(bool locked);       // 规则是否被锁

  private:
    void tick();                                 // 每秒推进失效判断
    MonitorDatabase m_database;                  // 唯一业务连接、SQL 与事务
    MonitorRecords m_records;                    // 报警/任务记录的分页和筛选
    MonitorTasks *m_tasks = nullptr;              // 当前任务生命周期和四区统计；QObject 子对象
    std::array<ZoneMonitor, 4> m_zones;          // 四个区域的状态机
    std::array<qint64, 8> m_alarmIds{};          // zone*2+metric → 未恢复报警 id
    bool m_ready = false, m_acquiring = false, m_simulator = false; // 就绪、采集中、模拟器
    QTimer *m_timer = nullptr;                   // 一秒心跳
};
