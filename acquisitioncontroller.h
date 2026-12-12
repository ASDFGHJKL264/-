#pragma once
#include "sensortransport.h"
#include <QTimer>
#include <QVariantMap>
#include <array>

class AcquisitionController final : public QObject {
    Q_OBJECT
public:
    // 连接状态和用户会话是两回事：重连时会话仍然开着。
    enum ConnectionState { Stopped, Connecting, Connected, Reconnecting };
    Q_ENUM(ConnectionState)
    explicit AcquisitionController(QObject *parent = nullptr, SensorTransport *transport = nullptr);
    static constexpr int MaximumPendingSamples = 64; // 已采到但还没存完的样本上限
    bool start(const AppConfig &config);             // 开始一次采集会话
    void stop();                                     // 停采集，取消重连
    bool active() const { return m_active; }         // 会话是否还在
    ConnectionState connectionState() const { return m_connectionState; } // 当前连接状态
    void sampleProcessed();                          // 存完一条，归还一个名额
    QVariantMap metrics() const;                     // 采集和重连统计
signals:
    void sampleReady(int zone, double temperature, double humidity, qint64 monotonic,
                     const QString &wallTime);       // 读到一条有效样本
    void sampleLost(int zone);                       // 这一路这次没读到
    void sessionChanged(bool active, bool simulator); // 会话开始或结束
    void connectionStateChanged(AcquisitionController::ConnectionState state); // 连接状态变了
    void logMessage(const QString &message, bool warning); // 给界面发一条日志
private:
    friend class AcquisitionTests;
    void poll();                                     // 轮到哪一路就读哪一路
    void complete(quint64 id, bool ok, double t, double h, const QString &error); // 处理读取结果
    void schedule();                                 // 按节拍安排下一次读取
    void reconnect();                                // 到点后尝试重连
    void connectionLost(const QString &reason);      // 断线后的收尾和重试安排
    void connectionEstablished();                    // 连接可用后恢复轮询
    void setConnectionState(ConnectionState state);  // 改状态并通知界面
    SensorTransport *m_transport;                    // 实际发 Modbus 请求的对象
    QTimer m_timer, m_reconnectTimer;                // 读取节拍定时器、重连等待定时器
    AppConfig m_config;                              // 本次会话的配置快照
    bool m_active = false, m_pending = false;        // 会话是否开着、是否有请求在途
    bool m_opening = false, m_stopping = false, m_sessionAnnounced = false; // 打开中、停止中、会话已通知
    ConnectionState m_connectionState = Stopped;     // 当前连接状态
    quint64 m_requestId = 0, m_requests = 0, m_success = 0, m_failed = 0, m_late = 0; // 请求号与计数
    quint64 m_pauses = 0;                            // 因存储满而暂停的次数
    int m_current = -1, m_inFlight = 0, m_peak = 0, m_slotMs = 500; // 当前路、在途数、峰值、单路间隔
    qint64 m_nextDue = 0, m_connectDeadline = 0;     // 下次读取时刻、连接截止时刻
    int m_retryStep = 0, m_reconnectDelayMs = 0;     // 退避档位、本次等待毫秒
    quint64 m_reconnectAttempts = 0, m_reconnectSuccesses = 0; // 重连尝试和成功次数
    qint64 m_offlineSince = -1, m_offlineMs = 0;     // 本次离线起点、累计离线时长
    std::array<qint64, 4> m_lastSample{{-1, -1, -1, -1}}; // 每路上次采样的时间
    std::array<qint64, 4> m_maxInterval{};           // 每路见过的最长正常间隔
};
