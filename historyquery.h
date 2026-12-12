#pragma once
#include <QObject>
#include <QThread>
#include <QVariantList>

class HistoryQuery final : public QObject {
    Q_OBJECT
public:
    enum Operation { Samples };              // 目前只查原始样本
    enum Source { All = -1, Hardware = 0, Simulator = 1, Unknown = 2 };
    static constexpr int PageSize = 500;     // 每页条数
    HistoryQuery(const QString &databasePath, QObject *parent = nullptr); // 起查询线程
    ~HistoryQuery() override;                // 等当前查询结束再退
    bool run(Operation operation, const QString &from = {}, const QString &to = {},
             int sensor = -1, int offset = 0, Source source = All); // 发起一页查询
signals:
    void finished(int operation, const QVariantList &rows, bool hasMore, const QString &error); // 查询结果
private:
    QThread m_thread;      // 查询线程
    QObject *m_worker;     // 线程里的任务接收者
    QString m_path;        // 库文件路径
    bool m_busy = false;   // 是否已有查询在跑
};
