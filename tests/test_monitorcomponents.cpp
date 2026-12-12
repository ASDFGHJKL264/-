#include "databasebootstrap.h"
#include "monitordatabase.h"
#include "monitorrecords.h"
#include "monitortasks.h"

#include <QSqlDatabase>
#include <QTemporaryDir>
#include <QtTest>

class MonitorComponentTest final : public QObject
{
    Q_OBJECT
private slots:
    void lockPrecedesHistoryCleanupAndErrorsAreDistinct()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto path = dir.filePath("locked.db");
        MonitorDatabase owner({}), contender({});
        QVERIFY(owner.open(path));
        QVERIFY(owner.execute("INSERT INTO sensor_history(sample_time,sensor_index,sensor_name,"
                              "slave_id,temperature,humidity) VALUES('2000-01-01',0,'test',1,20,50)"));
        QVERIFY(!contender.open(path));
        QCOMPARE(owner.rows("SELECT * FROM sensor_history").value().size(), 1);
        QVERIFY(!owner.rows("SELECT * FROM missing_table").has_value());
        QVERIFY(owner.rows("SELECT * FROM monitor_tasks").value().isEmpty());
        owner.close();
        QVERIFY(contender.open(path));
        QVERIFY(contender.rows("SELECT * FROM sensor_history").value().isEmpty());
    }

    void databaseReleasesConnectionAndLock()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto path = dir.filePath("components.db");
        {
            DatabaseBootstrap bootstrap(path);
            QVERIFY(bootstrap.initialize());
        }
        auto before = QSqlDatabase::connectionNames();
        before.sort();
        QStringList errors;
        {
            MonitorDatabase database([&](const QString &text, bool warning) {
                if (warning)
                    errors.append(text);
            });
            QVERIFY(database.open(path));
            QVERIFY(database.beginTransaction());
            QVERIFY(database.execute(
                "INSERT INTO monitor_actions(time,kind,detail) VALUES('now','test','rollback')"));
            QCOMPARE(database.rows("SELECT * FROM monitor_actions").value().size(), 1);
            database.rollback();
            QVERIFY(database.rows("SELECT * FROM monitor_actions").value().isEmpty());
            database.close();
            database.close(); // 显式停止后析构也会清理，必须允许重复关闭。
            QVERIFY(database.open(path)); // 上一次关闭必须同时释放连接和单实例锁。
        }
        auto after = QSqlDatabase::connectionNames();
        after.sort();
        QCOMPARE(after, before);
        QVERIFY2(errors.isEmpty(), qPrintable(errors.join('\n')));
    }

    void recordsShareTheUncommittedConnection()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto path = dir.filePath("record-transaction.db");
        {
            DatabaseBootstrap bootstrap(path);
            QVERIFY(bootstrap.initialize());
        }
        MonitorDatabase database([](const QString &, bool) {});
        QVERIFY(database.open(path));
        MonitorRecords records(database);
        QVERIFY(database.beginTransaction());
        QVERIFY(database.execute(
            "INSERT INTO monitor_tasks(name,started_at,status,simulator,interval_ms) "
            "VALUES('not committed','now','running',1,500)"));
        const auto tasks = records.taskRecords().value();
        QCOMPARE(tasks.size(), 1); // 若误开第二条连接，就看不到这个尚未提交的任务。
        QCOMPARE(tasks.first().toMap()["name"].toString(), QString("not committed"));
        database.rollback();
        records.reload();
        QVERIFY(records.taskRecords().value().isEmpty());
        QCOMPARE(records.taskPageInfo()["number"].toInt(), 1);
    }

    void taskFailureRestoresStatsAndKeepsTaskActive()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto path = dir.filePath("task-transaction.db");
        {
            DatabaseBootstrap bootstrap(path);
            QVERIFY(bootstrap.initialize());
        }
        MonitorDatabase database([](const QString &, bool) {});
        QVERIFY(database.open(path));
        qint64 now = 1000;
        MonitorTasks tasks(database, [&now] { return now; });
        std::array<ZoneMonitor, 4> zones;
        for (int i = 0; i < 4; ++i)
            zones[i].rule.name = QString("zone-%1").arg(i + 1);
        QSignalSpy changes(&tasks, &MonitorTasks::taskChanged);
        QVERIFY(tasks.start("shared transaction", {0}, 500, true, true, true, zones));
        const auto taskId = tasks.id();
        QCOMPARE(changes.size(), 1);
        QVERIFY(tasks.active());
        QVERIFY(tasks.contains(0));
        QVERIFY(!tasks.contains(1));

        // 模拟采样事务：统计在同一连接中可见，回滚时也要恢复内存快照。
        const auto before = tasks.stats();
        QVERIFY(database.beginTransaction());
        tasks.observe(0, now, zones[0].rule, 80, 50);
        QVERIFY(tasks.persist());
        QCOMPARE(database.rows("SELECT samples FROM monitor_task_zones WHERE task_id=?", {taskId}).value()
                     .first().toMap()["samples"].toLongLong(), qint64(1));
        database.rollback();
        tasks.restoreStats(before);
        QCOMPARE(tasks.stats()[0].samples, qint64(0));
        QCOMPARE(database.rows("SELECT samples FROM monitor_task_zones WHERE task_id=?", {taskId}).value()
                     .first().toMap()["samples"].toLongLong(), qint64(0));

        QVERIFY(database.beginTransaction());
        tasks.observe(0, now, zones[0].rule, 80, 50);
        QVERIFY(tasks.persist());
        QVERIFY(database.commitTransaction());
        const auto beforeFinish = tasks.stats();

        // 结束任务的 SQL 失败，不能提前清掉任务或发送“已结束”。
        QVERIFY(database.execute(
            "CREATE TRIGGER reject_finish BEFORE UPDATE OF status ON monitor_tasks "
            "WHEN NEW.status='completed' BEGIN SELECT RAISE(ABORT,'injected'); END"));
        now += 1000;
        QVERIFY(!tasks.finish("completed"));
        QVERIFY(tasks.active());
        QCOMPARE(changes.size(), 1);
        QCOMPARE(tasks.stats()[0].lastTime, beforeFinish[0].lastTime);
        QCOMPARE(tasks.stats()[0].tempExceededMs, beforeFinish[0].tempExceededMs);
        QCOMPARE(database.rows("SELECT status FROM monitor_tasks WHERE id=?", {taskId}).value()
                     .first().toMap()["status"].toString(), QString("running"));
        QVERIFY(database.execute("DROP TRIGGER reject_finish"));
        now += 6000; // 已超过有效保持上限，结束结算仍最多计入规则的 staleMs。
        QVERIFY(tasks.finish("completed"));
        QVERIFY(!tasks.active());
        QCOMPARE(changes.size(), 2);
        QCOMPARE(database.rows(
                     "SELECT temp_exceeded_ms FROM monitor_task_zones WHERE task_id=?", {taskId}).value()
                     .first().toMap()["temp_exceeded_ms"].toLongLong(),
                 qint64(zones[0].rule.staleMs));
        QVERIFY(!tasks.finish("completed"));
        QCOMPARE(changes.size(), 2);
    }
};

QTEST_GUILESS_MAIN(MonitorComponentTest)
#include "test_monitorcomponents.moc"
