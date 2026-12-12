#pragma once
#include <QString>
#include <QVector>
#include <array>

struct ZoneRule {
    QString name;                    // 区域名称
    bool monitored = true;           // 是否参与业务报警
    double tempMin = -20, tempMax = 60, humMin = 10, humMax = 90; // 温湿度上下限
    double tempHysteresis = 1, humHysteresis = 2; // 回差，防止在阈值附近抖动
    int holdMs = 10000, recoveryMs = 5000, staleMs = 5000; // 持续多久报警、恢复多久解除、多久没数据算失效
    bool valid() const;              // 规则是否合法
};

struct AlarmTransition {
    enum Kind { Raised, Recovered } kind; // 报警发生或恢复
    int metric;    // 0 温度，1 湿度
    int direction; // -1 低于下限，+1 高于上限
    double value;  // 触发时的数值
};

// 纯业务状态，时间用单调毫秒，不依赖系统时钟。
class ZoneMonitor
{
  public:
    ZoneRule rule;
    struct Channel {
        bool active = false;         // 是否已经报警
        int direction = 0, pendingDirection = 0; // 报警方向、待确认方向
        qint64 pendingSince = -1, recoverySince = -1; // 待报警起始、恢复计时起始
    };
    std::array<Channel, 2> channels; // 温度、湿度两个通道
    qint64 lastSample = -1;          // 上次样本的时间
    bool validData = false;          // 当前数据是否有效
    QVector<AlarmTransition> sample(qint64 now, double temperature, double humidity); // 喂一条样本，返回状态变化
    // 数据断了：停掉待确认和恢复计时，但不清除已经发生的报警。
    void invalidate();
    void tick(qint64 now);           // 每秒检查一次数据是否过期
    QString status() const;          // 正常、报警中、失效等文字
};

struct TaskStats {
    qint64 samples = 0, occupiedSlots = 0, lastSlot = -1, lastTime = -1; // 样本数、占用槽、上一条槽和时间
    qint64 tempExceededMs = 0, humExceededMs = 0; // 温湿度累计超限时长
    bool previousTempExceeded = false, previousHumExceeded = false; // 上一条是否超限
    double tempMin = 0, tempMax = 0, humMin = 0, humMax = 0; // 任务期间的极值
    void accrue(qint64 now, int staleMs);   // 结算上一条到现在的超限时间
    void observe(qint64 offsetMs, int intervalMs, const ZoneRule &rule, double t, double h); // 记一条任务样本
    void invalidate(qint64 now, int staleMs); // 数据断了，先结算再停表
    qint64 expected(qint64 durationMs, int intervalMs) const; // 这段时间理论上有多少槽
};
