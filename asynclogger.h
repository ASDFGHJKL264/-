#pragma once
#include <QObject>
#include <QThread>

class AsyncLogger final : public QObject {
    Q_OBJECT
public:
    explicit AsyncLogger(const QString &directory, QObject *parent = nullptr); // 起一个写日志的后台线程
    ~AsyncLogger() override;                 // 等已收下的日志写完再退出
    void append(const QString &line);        // 投递一行日志，满了就丢弃
    quint64 dropped() const { return m_dropped; } // 被丢弃的条数
signals:
    void error(const QString &message);      // 写盘或轮转失败
private:
    QThread m_thread;        // 写文件用的线程
    QObject *m_worker;       // 线程里的任务接收者
    QString m_directory;     // 日志目录
    int m_pending = 0;       // 已收下但还没写完的条数
    quint64 m_dropped = 0;   // 因队列满丢掉的条数
};
