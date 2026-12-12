#pragma once
#include "acquisitioncontroller.h"
#include "monitorservice.h"
#include "monitorcontroller.h"
#include <QThread>

// 把采集、业务线程和界面接起来；本身没有界面，也不写 SQL。
class MonitoringController final : public QObject {
    Q_OBJECT
public:
    MonitoringController(const QString &databasePath, const AppConfig &defaults,
                         QObject *parent = nullptr, SensorTransport *transport = nullptr); // 建对象、起线程
    ~MonitoringController() override;        // 析构时兜底关闭
    bool start(const AppConfig &config);     // 开始采集
    void stop();                             // 停采集
    void shutdown();                         // 按顺序收掉线程和数据库
    MonitorService *service() const { return m_service; }   // 业务服务
    MonitorController *monitor() const { return m_monitor; } // 界面命令入口
    QVariantMap metrics() const;             // 采集和存储统计
signals:
    void ready(bool ok);                     // 后台是否就绪
    void sampleReady(int zone, double temperature, double humidity); // 新样本
    void sessionChanged(bool active);        // 会话开始或结束
    void connectionStateChanged(AcquisitionController::ConnectionState state); // 连接状态
    void logMessage(const QString &message, bool warning); // 日志
private:
    AcquisitionController m_acquisition;     // 采集调度，留在 GUI 线程
    QThread m_thread;                        // 业务线程
    MonitorService *m_service = nullptr;     // 业务服务，跑在业务线程
    MonitorController *m_monitor = nullptr;  // 界面命令适配层
    AppConfig m_sessionConfig;               // 本次会话配置快照
    bool m_ready = false;                    // 后台是否就绪
    bool m_shuttingDown = false;             // 是否正在关闭
    quint64 m_saved = 0, m_failed = 0;       // 保存成功和失败数
    qint64 m_maxStorageMs = 0;               // 最慢一次写库耗时
};
