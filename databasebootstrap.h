#ifndef DATABASEBOOTSTRAP_H
#define DATABASEBOOTSTRAP_H

#include <QSqlDatabase>
#include <QString>

// 启动时临时建表、清历史；运行期的写入都在 MonitorService 自己的连接里。
class DatabaseBootstrap
{
public:
    explicit DatabaseBootstrap(const QString &path = {}); // 记住库文件路径
    ~DatabaseBootstrap();                                 // 关连接并注销

    bool initialize(QString *errorMessage = nullptr);     // 打开库、建样本表和索引
    // 用调用方的连接建业务表，并在一个事务里迁移旧报警。
    static bool initializeMonitoring(QSqlDatabase &db, QString *errorMessage = nullptr);
    bool cleanupOldData(int retentionDays, QString *errorMessage = nullptr); // 删除过期样本
    QString connectionName() const;                       // 当前连接名
    QString databasePath() const;                         // 库文件完整路径

private:
    bool executeSchema(QString *errorMessage);            // 建样本表和索引
    QString m_connectionName;                             // 连接名
    QString m_path;                                       // 库文件路径
    QSqlDatabase m_database;                              // 临时连接
};

#endif
