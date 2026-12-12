#pragma once

#include "monitorcore.h"
#include <QObject>
#include <QList>
#include <functional>

class MonitorDatabase;

// 只管当前监测任务及其统计。与 MonitorService 共用线程和数据库连接，
// 不接触窗口、分页或采集调度，也不单独开启样本事务。
class MonitorTasks final : public QObject
{
    Q_OBJECT
  public:
    using Stats = std::array<TaskStats, 4>;
    using Clock = std::function<qint64()>;

    MonitorTasks(MonitorDatabase &database, Clock clock, QObject *parent = nullptr);

    bool active() const { return m_taskId != 0; }
    qint64 id() const { return m_taskId; }
    bool contains(int zone) const { return m_taskZones.contains(zone); }
    Stats stats() const { return m_stats; }
    void restoreStats(const Stats &stats);

    void observe(int zone, qint64 monotonic, const ZoneRule &rule,
                 double temperature, double humidity);
    void lost(int zone, qint64 now, int staleMs);
    bool persist();
    bool start(const QString &name, const QList<int> &zones, int intervalMs,
               bool ready, bool acquiring, bool simulator,
               const std::array<ZoneMonitor, 4> &zoneStates);
    bool finish(const QString &status);

  signals:
    void taskChanged(bool active, const QString &name);
    void logMessage(const QString &message, bool warning);

  private:
    MonitorDatabase &m_database;
    Clock m_clock;                         // 与采集、报警使用同一单调时钟
    Stats m_stats;                         // 四区统计，失败时由外层恢复快照
    std::array<int, 4> m_staleMs{};        // 任务规则快照中的失效期限，结束时结算用
    QList<int> m_taskZones;                // 当前任务参与区域
    qint64 m_taskId = 0, m_started = 0;   // 当前任务 id、开始的单调时刻
    int m_interval = 500;                 // 任务目标采样周期
};
