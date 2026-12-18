#include "monitorcontroller.h"
#include "zonerulecodec.h"
#include "monitordialog.h"
#include "monitorservice.h"
#include <QtTest>
#include <QTemporaryDir>
#include <QSqlQuery>
#include <QTabWidget>
#include <QTableWidget>
#include <QPushButton>
#include <QLineEdit>
#include <QFontDatabase>
#include <QComboBox>
#include <QLabel>
#include <QJsonDocument>
#include <QCheckBox>
#include <QDateTimeEdit>
#include "databasebootstrap.h"
#include "sensorconfigdialog.h"
#include "appconfig.h"
#include <QSpinBox>
#include <QDoubleSpinBox>
#include <QPlainTextEdit>
#include <QDialogButtonBox>

class MonitorUiTest : public QObject
{
    Q_OBJECT
  private slots:

    void designerSensorFieldsMapToTheCorrectModules()
    {
        QTemporaryDir dir;
        auto config = ConfigStore::load(dir.filePath("config.ini"));
        SensorConfigDialog dialog(config);
        for (int i = 1; i <= 4; ++i) {
            dialog.findChild<QCheckBox *>(QString("sensorEnabled%1").arg(i))->setChecked(true);
            dialog.findChild<QLineEdit *>(QString("sensorName%1").arg(i))->setText(QString("区域%1").arg(i));
            dialog.findChild<QSpinBox *>(QString("slaveId%1").arg(i))->setValue(10 + i);
            dialog.findChild<QComboBox *>(QString("registerType%1").arg(i))->setCurrentIndex(i % 2);
            dialog.findChild<QSpinBox *>(QString("temperatureRegister%1").arg(i))->setValue(20 + i);
            dialog.findChild<QSpinBox *>(QString("humidityRegister%1").arg(i))->setValue(30 + i);
        }
        dialog.findChild<QCheckBox *>("simulatorCheck")->setChecked(true);
        dialog.findChild<QSpinBox *>("pollInterval")->setValue(1200);
        dialog.show();
        QVERIFY(dialog.grab().save("designer-sensor-config.png"));
        dialog.findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save)->click();
        QCOMPARE(dialog.result(), int(QDialog::Accepted));
        config = dialog.config();
        QVERIFY(config.simulatorEnabled);
        QCOMPARE(config.pollIntervalMs, 1200);
        for (int i = 0; i < 4; ++i) {
            const auto &sensor = config.sensors[i];
            QVERIFY(sensor.enabled);
            QCOMPARE(sensor.name, QString("区域%1").arg(i + 1));
            QCOMPARE(sensor.slaveId, 11 + i);
            QCOMPARE(sensor.useInputRegisters, (i + 1) % 2 == 1);
            QCOMPARE(sensor.temperatureRegister, 21 + i);
            QCOMPARE(sensor.humidityRegister, 31 + i);
        }
    }

    void designerRulesAndAcknowledgementPersistUserInput()
    {
        QTemporaryDir dir;
        const auto path = dir.filePath("designer-ui.db");
        {
            DatabaseBootstrap schema(path);
            QVERIFY(schema.initialize());
        }
        QVariantList defaults;
        for (int i = 0; i < 4; ++i) {
            ZoneRule rule;
            rule.name = QString("区域%1").arg(i + 1);
            rule.holdMs = 0;
            defaults.append(ZoneRuleCodec::encode(rule));
        }
        MonitorService service;
        MonitorController controller(&service);
        service.initialize(path, defaults);
        MonitorDialog dialog(&controller, {0, 1, 2, 3}, 500);
        dialog.show();
        QTRY_COMPARE(dialog.findChild<QLineEdit *>("ruleName1")->text(), QString("区域1"));
        for (int i = 1; i <= 4; ++i) {
            dialog.findChild<QLineEdit *>(QString("ruleName%1").arg(i))->setText(QString("新区域%1").arg(i));
            dialog.findChild<QCheckBox *>(QString("ruleMonitored%1").arg(i))->setChecked(i % 2 == 1);
            const double values[] = {-10.0 - i, 40.0 + i, 15.0 + i, 80.0 + i, 0.5, 1.5};
            for (int c = 0; c < 6; ++c)
                dialog.findChild<QDoubleSpinBox *>(QString("ruleValue%1_%2").arg(i).arg(c))->setValue(values[c]);
            dialog.findChild<QSpinBox *>(QString("ruleSeconds%1_0").arg(i))->setValue(0);
            dialog.findChild<QSpinBox *>(QString("ruleSeconds%1_1").arg(i))->setValue(i);
            dialog.findChild<QSpinBox *>(QString("ruleSeconds%1_2").arg(i))->setValue(10 + i);
        }
        QSignalSpy views(&service, &MonitorService::viewReady);
        dialog.findChild<QPushButton *>("saveRulesButton")->click();
        QTRY_VERIFY(!views.isEmpty());
        const auto rules = views.last()[0].toMap()["rules"].toList();
        QCOMPARE(rules.size(), 4);
        for (int i = 0; i < 4; ++i) {
            const auto rule = ZoneRuleCodec::decode(rules[i].toMap());
            QCOMPARE(rule.name, QString("新区域%1").arg(i + 1));
            QCOMPARE(rule.monitored, i % 2 == 0);
            QCOMPARE(rule.tempMin, -11.0 - i);
            QCOMPARE(rule.tempMax, 41.0 + i);
            QCOMPARE(rule.humMin, 16.0 + i);
            QCOMPARE(rule.humMax, 81.0 + i);
            QCOMPARE(rule.tempHysteresis, 0.5);
            QCOMPARE(rule.humHysteresis, 1.5);
            QCOMPARE(rule.holdMs, 0);
            QCOMPARE(rule.recoveryMs, (i + 1) * 1000);
            QCOMPARE(rule.staleMs, (11 + i) * 1000);
        }
        service.session(true, true);
        service.sample(0, "模块1", 1, 80, 50, MonitorService::monotonicMs(),
                       QDateTime::currentDateTime().toString(Qt::ISODateWithMs));
        dialog.findChild<QTabWidget *>()->setCurrentIndex(1);
        auto *alarms = dialog.findChild<QTableWidget *>("businessAlarmTable");
        QTRY_COMPARE(alarms->rowCount(), 1);
        alarms->selectRow(0);
        bool cancelled = false;
        QTimer::singleShot(0, &dialog, [&] {
            auto *form = dialog.findChild<QDialog *>("AlarmAcknowledgementDialog");
            if (form) {
                cancelled = true;
                form->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Cancel)->click();
            }
        });
        dialog.findChild<QPushButton *>("acknowledgeAlarmButton")->click();
        QVERIFY(cancelled);
        QCOMPARE(alarms->item(0, 6)->text(), QString("未确认"));
        bool accepted = false;
        QTimer::singleShot(0, &dialog, [&] {
            auto *form = dialog.findChild<QDialog *>("AlarmAcknowledgementDialog");
            if (form) {
                accepted = true;
                form->findChild<QLineEdit *>("operatorName")->setText("操作员甲");
                form->findChild<QPlainTextEdit *>("handlingNote")->setPlainText("已检查设备\n等待恢复");
                form->grab().save("designer-alarm-acknowledgement.png");
                form->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
            }
        });
        dialog.findChild<QPushButton *>("acknowledgeAlarmButton")->click();
        QVERIFY(accepted);
        QTRY_COMPARE(alarms->item(0, 8)->text(), QString("操作员甲"));
        QCOMPARE(alarms->item(0, 9)->text(), QString("已检查设备\n等待恢复"));
        QCOMPARE(alarms->item(0, 7)->text(), QString("未恢复"));
        service.shutdown();
    }
    void legacyArchiveSharesAlarmWindowWithoutFakeLifecycle()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto path = dir.filePath("legacy-ui.db");
        {
            DatabaseBootstrap schema(path);
            QVERIFY(schema.initialize());
            auto db = QSqlDatabase::database(schema.connectionName());
            QSqlQuery q(db);
            QVERIFY(q.exec("CREATE TABLE alarm_history(id INTEGER PRIMARY KEY,alarm_time TEXT,sensor_index INTEGER,sensor_name TEXT,slave_id INTEGER,alarm_type TEXT,alarm_value REAL,minimum_value REAL,maximum_value REAL)"));
            QVERIFY(q.exec("INSERT INTO alarm_history VALUES(9,'2020-01-01T08:00:00+08:00',0,'原区域',7,'温度',80,0,60)"));
        }
        MonitorService service;
        MonitorController uiController(&service);
        service.initialize(path, {});
        MonitorDialog dialog(&uiController, {0}, 500);
        dialog.show();
        auto *filter = dialog.findChild<QComboBox *>("alarmRecordFilter");
        auto *alarms = dialog.findChild<QTableWidget *>("businessAlarmTable");
        QVERIFY(filter && alarms);
        QTRY_COMPARE(alarms->rowCount(), 0);
        filter->setCurrentIndex(4);
        QTRY_COMPARE(alarms->rowCount(), 1);
        QCOMPARE(alarms->item(0, 2)->text(), QString("温度"));
        QCOMPARE(alarms->item(0, 6)->text(), QString("未知（旧版归档）"));
        QCOMPARE(alarms->item(0, 7)->text(), QString("未知（旧版归档）"));
        QCOMPARE(alarms->item(0, 10)->text(), QString("未知（旧版归档）"));
        QCOMPARE(alarms->item(0, 11)->text(), QString("7"));
        QCOMPARE(alarms->item(0, 12)->text(), QString("0"));
        QCOMPARE(alarms->item(0, 13)->text(), QString("60"));
        QVERIFY(alarms->item(0, 14)->text().contains("2020-01-01T08:00:00+08:00"));
        QVERIFY(alarms->item(0, 0)->data(Qt::UserRole).toBool());
        auto *zone = dialog.findChild<QComboBox *>("alarmZoneFilter");
        auto *search = dialog.findChild<QPushButton *>("searchAlarmHistory");
        auto *useTime = dialog.findChild<QCheckBox *>("alarmUseTimeFilter");
        auto *from = dialog.findChild<QDateTimeEdit *>("alarmTimeFrom");
        auto *to = dialog.findChild<QDateTimeEdit *>("alarmTimeTo");
        QVERIFY(zone && search && useTime && from && to);
        zone->setCurrentIndex(2);
        search->click();
        QTRY_COMPARE(alarms->rowCount(), 0);
        zone->setCurrentIndex(1);
        const auto occurred = QDateTime::fromString("2020-01-01T00:00:00.000Z", Qt::ISODateWithMs);
        from->setDateTime(occurred.toLocalTime());
        to->setDateTime(occurred.toLocalTime());
        useTime->setChecked(true);
        search->click();
        QTRY_COMPARE(alarms->rowCount(), 1);
        {
            MonitorDialog reopened(&uiController, {0}, 500);
            auto *table = reopened.findChild<QTableWidget *>("businessAlarmTable");
            QTRY_COMPARE(table->rowCount(), 1);
            QCOMPARE(reopened.findChild<QComboBox *>("alarmZoneFilter")->currentData().toInt(), 0);
            QCOMPARE(reopened.findChild<QComboBox *>("alarmRecordFilter")->currentIndex(), 4);
            QVERIFY(reopened.findChild<QCheckBox *>("alarmUseTimeFilter")->isChecked());
            QCOMPARE(reopened.findChild<QDateTimeEdit *>("alarmTimeFrom")->dateTime().toUTC(), occurred);
            QCOMPARE(reopened.findChild<QDateTimeEdit *>("alarmTimeTo")->dateTime().toUTC(), occurred);
        }
        from->setDateTime(occurred.addMSecs(1).toLocalTime());
        to->setDateTime(occurred.addSecs(1).toLocalTime());
        search->click();
        QTRY_COMPARE(alarms->rowCount(), 0);
        useTime->setChecked(false);
        search->click();
        QTRY_COMPARE(alarms->rowCount(), 1);
        dialog.findChild<QTabWidget *>()->setCurrentIndex(1);
        QVERIFY(dialog.grab().save("unified-alarm-archive.png"));
        service.shutdown();
    }

    void initTestCase()
    {
#ifdef Q_OS_WIN
        const int id = QFontDatabase::addApplicationFont("C:/Windows/Fonts/msyh.ttc");
        const auto families = QFontDatabase::applicationFontFamilies(id);
        if (!families.isEmpty())
            QApplication::setFont(QFont(families.first(), 10));
#endif
    }
    void workflowAndRender()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto path = dir.filePath("ui.db");
        auto db = QSqlDatabase::addDatabase("QSQLITE", "ui-reader");
        db.setDatabaseName(path);
        QVERIFY(db.open());
        {
            QSqlQuery q(db);
            QVERIFY(q.exec(
                "CREATE TABLE sensor_history(sample_time TEXT,sensor_index INTEGER,sensor_name TEXT,slave_id INTEGER,temperature REAL,humidity REAL)"));
            QVERIFY(q.exec(
                "CREATE TABLE alarm_history(alarm_time TEXT,sensor_index INTEGER,sensor_name TEXT,slave_id INTEGER,alarm_type TEXT,alarm_value REAL,minimum_value REAL,maximum_value REAL)"));
        }
        QVariantList defaults;
        for (int i = 0; i < 4; ++i) {
            ZoneRule r;
            r.name = QString("实验区域%1").arg(i + 1);
            r.holdMs = 0;
            defaults.append(ZoneRuleCodec::encode(r));
        }
        MonitorService service;
        MonitorController uiController(&service);
        service.initialize(path, defaults);
        service.session(true, true);
        {
            MonitorDialog dialog(&uiController, {0, 1, 2, 3}, 500);
            dialog.show();
            QTest::qWait(100);
            auto *tabs = dialog.findChild<QTabWidget *>();
            QVERIFY(tabs);
            QCOMPARE(tabs->count(), 3);
            QVERIFY(dialog.grab().save("business-rules.png"));
            tabs->setCurrentIndex(2);
            auto edits = tabs->widget(2)->findChildren<QLineEdit *>();
            QCOMPARE(edits.size(), 1);
            edits.first()->setText("四区域演示任务");
            QPushButton *start = nullptr, *finish = nullptr;
            for (auto *b : dialog.findChildren<QPushButton *>()) {
                if (b->text() == "开始任务")
                    start = b;
                if (b->text() == "结束任务")
                    finish = b;
            }
            QVERIFY(start && finish);
            QVERIFY(start->isEnabled());
            QTest::mouseClick(start, Qt::LeftButton);
            QTRY_VERIFY(finish->isEnabled());
            service.sample(0, "模块1", 1, 80, 50, MonitorService::monotonicMs(),
                           "2026-09-16T10:00:00.000");
            tabs->setCurrentIndex(1);
            service.refresh();
            QTest::qWait(50);
            auto *alarmTable = tabs->widget(1)->findChild<QTableWidget *>();
            QCOMPARE(alarmTable->rowCount(), 1);
            QVERIFY(dialog.grab().save("business-alarms.png"));
            tabs->setCurrentIndex(2);
            QTest::mouseClick(finish, Qt::LeftButton);
            QTRY_VERIFY(!finish->isEnabled());
            QVERIFY(dialog.grab().save("business-tasks.png"));
        }
        service.shutdown();
        db.close();
        db = QSqlDatabase();
        QSqlDatabase::removeDatabase("ui-reader");
    }
    void historicalPagingFilteringAndOldReport()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto path = dir.filePath("ui-history.db");
        {
            DatabaseBootstrap schema(path);
            QString error;
            QVERIFY2(schema.initialize(&error), qPrintable(error));
        }
        QVariantList defaults;
        for (int i = 0; i < 4; ++i) {
            ZoneRule rule;
            rule.name = QString("区域%1").arg(i + 1);
            defaults.append(ZoneRuleCodec::encode(rule));
        }
        MonitorService service;
        MonitorController uiController(&service);
        service.initialize(path, defaults);
        auto db = QSqlDatabase::addDatabase("QSQLITE", "ui-history-inspector");
        db.setDatabaseName(path);
        QVERIFY(db.open());
        {
            QSqlQuery q(db);
            QVERIFY(db.transaction());
            QVERIFY(q.prepare("INSERT INTO monitor_alarms(id,zone,name,metric,direction,value,minimum,maximum,raised_at,ack_at,recovered_at,simulator) VALUES(?,0,'old zone',0,1,80,-20,60,'raised',?,?,0)"));
            for (int id = 1; id <= 552; ++id) {
                q.bindValue(0, id);
                q.bindValue(1, id <= 2 ? QVariant() : QVariant("ack"));
                q.bindValue(2, id == 1 ? QVariant() : QVariant("recovered"));
                QVERIFY(q.exec());
            }
            QVERIFY(q.prepare("INSERT INTO monitor_tasks(id,name,started_at,ended_at,status,simulator,interval_ms,elapsed_ms) VALUES(?,?,'start','end','completed',0,500,1000)"));
            for (int id = 1; id <= 205; ++id) {
                q.bindValue(0, id);
                q.bindValue(1, QString("old-task-%1").arg(id));
                QVERIFY(q.exec());
            }
            QVERIFY(q.prepare("INSERT INTO monitor_task_zones(task_id,zone,config) VALUES(1,0,?)"));
            q.addBindValue(QString::fromUtf8(QJsonDocument::fromVariant(defaults.first()).toJson(
                QJsonDocument::Compact)));
            QVERIFY(q.exec());
            QVERIFY(db.commit());
        }
        {
            MonitorDialog dialog(&uiController, {0}, 500);
            dialog.show();
            auto *tabs = dialog.findChild<QTabWidget *>();
            auto *alarms = dialog.findChild<QTableWidget *>("businessAlarmTable");
            auto *tasks = dialog.findChild<QTableWidget *>("businessTaskTable");
            auto *alarmNext = dialog.findChild<QPushButton *>("alarmNextPage");
            auto *alarmPrevious = dialog.findChild<QPushButton *>("alarmPreviousPage");
            auto *filter = dialog.findChild<QComboBox *>("alarmRecordFilter");
            auto *taskNext = dialog.findChild<QPushButton *>("taskNextPage");
            auto *taskPrevious = dialog.findChild<QPushButton *>("taskPreviousPage");
            auto *taskPage = dialog.findChild<QLabel *>("taskPageLabel");
            QVERIFY(tabs && alarms && tasks && alarmNext && alarmPrevious && filter && taskNext &&
                    taskPrevious && taskPage);
            QTRY_COMPARE(alarms->rowCount(), 101);
            QCOMPARE(alarms->item(0, 0)->text(), QString("1"));
            QVERIFY(!alarmPrevious->isEnabled());
            tabs->setCurrentIndex(1);
            for (int page = 0; page < 5; ++page) {
                QVERIFY(alarmNext->isEnabled());
                QTest::mouseClick(alarmNext, Qt::LeftButton);
                QTRY_VERIFY(dialog.findChild<QLabel *>("alarmPageLabel")->text().startsWith(
                    QString("第%1页").arg(page + 2)));
                QCOMPARE(alarms->item(0, 0)->text(), QString("1"));
                QVERIFY(alarms->rowCount() <= 108);
            }
            QVERIFY(!alarmNext->isEnabled());
            QCOMPARE(alarms->item(alarms->rowCount() - 1, 0)->text(), QString("2"));
            filter->setCurrentIndex(2);
            QTRY_COMPARE(alarms->rowCount(), 2);
            alarms->selectRow(1);
            service.refresh();
            QCOMPARE(alarms->item(alarms->currentRow(), 0)->text(), QString("2"));
            service.acknowledge(2, "operator", "old incident reviewed");
            QTRY_COMPARE(alarms->rowCount(), 1);
            QCOMPARE(alarms->item(0, 0)->text(), QString("1"));

            tabs->setCurrentIndex(2);
            QTRY_COMPARE(tasks->rowCount(), 100);
            QTest::mouseClick(taskNext, Qt::LeftButton);
            QTRY_VERIFY(taskPage->text().startsWith("第2页"));
            QTest::mouseClick(taskNext, Qt::LeftButton);
            QTRY_COMPARE(tasks->rowCount(), 5);
            QVERIFY(!taskNext->isEnabled());
            QVERIFY(taskPrevious->isEnabled());
            tasks->selectRow(4);
            QCOMPARE(tasks->item(tasks->currentRow(), 0)->text(), QString("1"));
            service.refresh();
            QCOMPARE(tasks->item(tasks->currentRow(), 0)->text(), QString("1"));
            QObject::disconnect(&uiController, SIGNAL(reportReady(QString)), &dialog, nullptr);
            QSignalSpy reports(&service, &MonitorService::reportReady);
            QTest::mouseClick(dialog.findChild<QPushButton *>("exportTaskReport"), Qt::LeftButton);
            QTRY_COMPARE(reports.size(), 1);
            QVERIFY(reports.last()[0].toString().contains("old-task-1"));
            service.session(true, false);
            service.startTask("new running task", {0}, 500);
            QTRY_VERIFY(taskPage->text().startsWith("第1页"));
            QCOMPARE(tasks->item(0, 0)->text(), QString("206"));
            QCOMPARE(tasks->item(0, 4)->text(), QString("running"));
            service.finishTask();
            QTRY_COMPARE(tasks->item(0, 4)->text(), QString("completed"));
        }
        service.shutdown();
        db.close();
        db = {};
        QSqlDatabase::removeDatabase("ui-history-inspector");
    }
};
QTEST_MAIN(MonitorUiTest)
#include "test_monitorui.moc"
