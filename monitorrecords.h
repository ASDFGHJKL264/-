#pragma once

#include <QList>
#include <optional>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

class MonitorDatabase;

// 工作线程内的记录查询组件：只保存分页/筛选状态，复用业务数据库连接。
// 不另建线程或连接，也不负责报警状态机、确认操作和任务生命周期。
class MonitorRecords final
{
  public:
    explicit MonitorRecords(MonitorDatabase &database);

    void reload();                              // 两类记录都回到第一页，保留当前筛选
    void browseAlarms(int direction, int filter = -1);
    void browseTasks(int direction);
    bool filterAlarmHistory(int zone, const QString &from, const QString &to,
                            QString *error = nullptr);
    void resetTasks();                          // 新建/结束任务后重新取最新任务快照
    void resetAlarmsIfFirstPage();               // 第一页跟进新报警，历史页保留游标

    std::optional<QVariantList> alarmRecords();
    std::optional<QVariantList> taskRecords();
    QVariantMap alarmPageInfo() const;
    QVariantMap taskPageInfo() const;

  private:
    struct RecordPage {
        QList<qint64> beforeIds{0};              // 每页的上界游标栈，0代表第一页
        qint64 snapshotId = 0, lastId = 0;
        bool hasMore = false;
    };
    static constexpr int RecordPageSize = 100;
    std::optional<QVariantList> readPage(RecordPage &page, QString sql, QVariantList args);
    static void movePage(RecordPage &page, int direction);
    static QVariantMap pageInfo(const RecordPage &page);

    MonitorDatabase &m_database;
    RecordPage m_alarmPage, m_taskPage;
    int m_alarmFilter = 0; // 0业务记录，1未恢复，2未确认，3已完成，4旧版归档
    int m_pinnedAlarms = 0;
    int m_alarmZone = -1;
    QString m_alarmFrom, m_alarmTo;
};
