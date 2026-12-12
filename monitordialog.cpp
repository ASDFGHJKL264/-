#include "monitordialog.h"
#include "ui_monitordialog.h"
#include "ui_alarmacknowledgementdialog.h"
#include "monitorcontroller.h"
#include "zonerulecodec.h"
#include <QTableWidget>
#include <QHeaderView>
#include <QLineEdit>
#include <QLabel>
#include <QCheckBox>
#include <QComboBox>
#include <QPushButton>
#include <QSpinBox>
#include <QDoubleSpinBox>
#include <QTabWidget>
#include <QMessageBox>
#include <QFileDialog>
#include <QSaveFile>
#include <QSignalBlocker>
#include <QJsonDocument>
#include <QDateTimeEdit>
#include <QDateTime>

namespace
{
QString selectedId(QTableWidget *table)
{
    const int row = table->currentRow();
    return row >= 0 && table->item(row, 0) ? table->item(row, 0)->text() : QString();
}
void restoreSelection(QTableWidget *table, const QString &id)
{
    if (id.isEmpty())
        return;
    for (int row = 0; row < table->rowCount(); ++row)
        if (table->item(row, 0)->text() == id) {
            table->selectRow(row);
            break;
        }
}
}
// 搭三个页签和表格
MonitorDialog::MonitorDialog(MonitorController *controller, const QList<int> &enabled, int interval,
                             QWidget *parent)
    : QDialog(parent), m_controller(controller), m_enabled(enabled), m_interval(interval)
{
    Ui::MonitorDialog ui;
    ui.setupUi(this);
    m_alarms = ui.businessAlarmTable;
    m_tasks = ui.businessTaskTable;
    m_name = ui.taskName;
    m_hint = ui.monitorHint;
    m_save = ui.saveRulesButton;
    m_start = ui.startTaskButton;
    m_finish = ui.finishTaskButton;
    m_alarmPrevious = ui.alarmPreviousPage;
    m_alarmNext = ui.alarmNextPage;
    m_taskPrevious = ui.taskPreviousPage;
    m_taskNext = ui.taskNextPage;
    m_alarmPageLabel = ui.alarmPageLabel;
    m_taskPageLabel = ui.taskPageLabel;
    m_alarmFilter = ui.alarmRecordFilter;
    m_ruleNames[0] = ui.ruleName1;
    m_ruleMonitored[0] = ui.ruleMonitored1;
    m_participants[0] = ui.participant1;
    m_ruleValues[0][0] = ui.ruleValue1_0;
    m_ruleValues[0][1] = ui.ruleValue1_1;
    m_ruleValues[0][2] = ui.ruleValue1_2;
    m_ruleValues[0][3] = ui.ruleValue1_3;
    m_ruleValues[0][4] = ui.ruleValue1_4;
    m_ruleValues[0][5] = ui.ruleValue1_5;
    m_ruleSeconds[0][0] = ui.ruleSeconds1_0;
    m_ruleSeconds[0][1] = ui.ruleSeconds1_1;
    m_ruleSeconds[0][2] = ui.ruleSeconds1_2;
    m_ruleNames[1] = ui.ruleName2;
    m_ruleMonitored[1] = ui.ruleMonitored2;
    m_participants[1] = ui.participant2;
    m_ruleValues[1][0] = ui.ruleValue2_0;
    m_ruleValues[1][1] = ui.ruleValue2_1;
    m_ruleValues[1][2] = ui.ruleValue2_2;
    m_ruleValues[1][3] = ui.ruleValue2_3;
    m_ruleValues[1][4] = ui.ruleValue2_4;
    m_ruleValues[1][5] = ui.ruleValue2_5;
    m_ruleSeconds[1][0] = ui.ruleSeconds2_0;
    m_ruleSeconds[1][1] = ui.ruleSeconds2_1;
    m_ruleSeconds[1][2] = ui.ruleSeconds2_2;
    m_ruleNames[2] = ui.ruleName3;
    m_ruleMonitored[2] = ui.ruleMonitored3;
    m_participants[2] = ui.participant3;
    m_ruleValues[2][0] = ui.ruleValue3_0;
    m_ruleValues[2][1] = ui.ruleValue3_1;
    m_ruleValues[2][2] = ui.ruleValue3_2;
    m_ruleValues[2][3] = ui.ruleValue3_3;
    m_ruleValues[2][4] = ui.ruleValue3_4;
    m_ruleValues[2][5] = ui.ruleValue3_5;
    m_ruleSeconds[2][0] = ui.ruleSeconds3_0;
    m_ruleSeconds[2][1] = ui.ruleSeconds3_1;
    m_ruleSeconds[2][2] = ui.ruleSeconds3_2;
    m_ruleNames[3] = ui.ruleName4;
    m_ruleMonitored[3] = ui.ruleMonitored4;
    m_participants[3] = ui.participant4;
    m_ruleValues[3][0] = ui.ruleValue4_0;
    m_ruleValues[3][1] = ui.ruleValue4_1;
    m_ruleValues[3][2] = ui.ruleValue4_2;
    m_ruleValues[3][3] = ui.ruleValue4_3;
    m_ruleValues[3][4] = ui.ruleValue4_4;
    m_ruleValues[3][5] = ui.ruleValue4_5;
    m_ruleSeconds[3][0] = ui.ruleSeconds4_0;
    m_ruleSeconds[3][1] = ui.ruleSeconds4_1;
    m_ruleSeconds[3][2] = ui.ruleSeconds4_2;
    for (int i = 0; i < 4; ++i) {
        m_participants[i]->setEnabled(enabled.contains(i));
        m_participants[i]->setChecked(enabled.contains(i));
    }
    for (auto *table : {m_alarms, m_tasks})
        table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);

    connect(m_save, &QPushButton::clicked, this, [this] {
        QVariantList rules;
        for (int i = 0; i < 4; ++i) {
            ZoneRule r;
            r.name = m_ruleNames[i]->text().trimmed();
            r.monitored = m_ruleMonitored[i]->isChecked();
            double *values[] = {&r.tempMin, &r.tempMax,        &r.humMin,
                                &r.humMax,  &r.tempHysteresis, &r.humHysteresis};
            for (int c = 3; c <= 8; ++c)
                *values[c - 3] = m_ruleValues[i][c - 3]->value();
            r.holdMs = m_ruleSeconds[i][0]->value() * 1000;
            r.recoveryMs = m_ruleSeconds[i][1]->value() * 1000;
            r.staleMs = m_ruleSeconds[i][2]->value() * 1000;
            if (!r.valid()) {
                QMessageBox::warning(this, "规则无效",
                                     "检查名称、上下限和回差：回差必须小于阈值区间的一半。");
                return;
            }
            rules.append(ZoneRuleCodec::encode(r));
        }
        m_controller->configure(rules);
    });
    auto *alarmFirst = ui.alarmFirstPage;
    auto *zoneFilter = ui.alarmZoneFilter;
    auto *useTime = ui.alarmUseTimeFilter;
    auto *from = ui.alarmTimeFrom;
    auto *to = ui.alarmTimeTo;
    auto *search = ui.searchAlarmHistory;
    for (int i = 0; i < zoneFilter->count(); ++i)
        zoneFilter->setItemData(i, i - 1);
    from->setDateTime(QDateTime::currentDateTime().addDays(-7));
    to->setDateTime(QDateTime::currentDateTime());
    for (auto *edit : {from, to})
        connect(useTime, &QCheckBox::toggled, edit, &QDateTimeEdit::setEnabled);
    connect(search, &QPushButton::clicked, this, [this, zoneFilter, useTime, from, to] {
        const int zone = zoneFilter->currentData().toInt();
        const auto start = useTime->isChecked() ? from->dateTime().toString(Qt::ISODateWithMs) : QString();
        const auto end = useTime->isChecked() ? to->dateTime().toString(Qt::ISODateWithMs) : QString();
        m_controller->filterAlarmHistory(zone, start, end);
    });
    // 只在重建窗口时恢复已应用的条件，后续后台刷新不覆盖正在编辑的输入。
    connect(m_controller, &MonitorController::viewReady, this,
            [zoneFilter, useTime, from, to](const QVariantMap &view) {
        const auto page = view["alarmPage"].toMap();
        zoneFilter->setCurrentIndex(zoneFilter->findData(page.value("zone", -1)));
        const auto start = QDateTime::fromString(page["from"].toString(), Qt::ISODateWithMs);
        const auto end = QDateTime::fromString(page["to"].toString(), Qt::ISODateWithMs);
        useTime->setChecked(start.isValid() && end.isValid());
        if (useTime->isChecked()) {
            from->setDateTime(start.toLocalTime());
            to->setDateTime(end.toLocalTime());
        }
    }, Qt::SingleShotConnection);
    connect(m_alarmFilter, &QComboBox::currentIndexChanged, this, [this](int filter) {
        m_controller->browseAlarms(0, filter);
    });
    for (auto *button : {alarmFirst, m_alarmPrevious, m_alarmNext}) {
        const int direction = button == alarmFirst ? 0 : button == m_alarmPrevious ? -1 : 1;
        connect(button, &QPushButton::clicked, this, [this, direction] {
            m_controller->browseAlarms(direction);
        });
    }
    auto *ack = ui.acknowledgeAlarmButton;
    connect(ack, &QPushButton::clicked, this, [this] {
        int row = m_alarms->currentRow();
        if (row < 0)
            return;
        if (m_alarms->item(row, 0)->data(Qt::UserRole).toBool()) {
            QMessageBox::information(this, "旧版归档", "旧版记录只读，无法补确认或推断恢复状态。");
            return;
        }
        const auto id = m_alarms->item(row, 0)->text().toLongLong();
        QDialog dialog(this);
        Ui::AlarmAcknowledgementDialog form;
        form.setupUi(&dialog);
        form.buttonBox->button(QDialogButtonBox::Ok)->setText("确认");
        form.buttonBox->button(QDialogButtonBox::Cancel)->setText("取消");
        if (dialog.exec() != QDialog::Accepted)
            return;
        m_controller->acknowledge(id, form.operatorName->text(), form.handlingNote->toPlainText());
    });
    auto *taskFirst = ui.taskFirstPage;
    for (auto *button : {taskFirst, m_taskPrevious, m_taskNext}) {
        const int direction = button == taskFirst ? 0 : button == m_taskPrevious ? -1 : 1;
        connect(button, &QPushButton::clicked, this, [this, direction] {
            m_controller->browseTasks(direction);
        });
    }
    auto *exportButton = ui.exportTaskReport;
    connect(m_start, &QPushButton::clicked, this, [this] {
        QList<int> zones;
        for (int i = 0; i < 4; ++i)
            if (m_enabled.contains(i) && m_participants[i]->isChecked())
                zones.append(i);
        const auto name = m_name->text();
        const int interval = m_interval;
        m_controller->startTask(name, zones, interval);
    });
    connect(m_finish, &QPushButton::clicked, this, [this] {
        m_controller->finishTask();
    });
    connect(exportButton, &QPushButton::clicked, this, [this] {
        int row = m_tasks->currentRow();
        if (row < 0)
            return;
        auto id = m_tasks->item(row, 0)->text().toLongLong();
        m_controller->report(id);
    });
    connect(m_controller, &MonitorController::reportReady, this, [this](const QString &csv) {
        auto path =
            QFileDialog::getSaveFileName(this, "导出任务报告", "监测任务报告.csv", "CSV (*.csv)");
        if (path.isEmpty())
            return;
        QSaveFile file(path);
        if (!file.open(QIODevice::WriteOnly) || file.write(csv.toUtf8()) < 0 || !file.commit())
            QMessageBox::warning(this, "导出失败", file.errorString());
        else
            QMessageBox::information(this, "导出完成",
                                     "任务报告已保存。超限时长为估算，缺失数据未计为正常。");
    });
    auto *reload = ui.reloadRecordsButton;
    connect(reload, &QPushButton::clicked, this, &MonitorDialog::refresh);
    connect(m_controller, &MonitorController::viewReady, this, &MonitorDialog::updateView);
    connect(m_controller, &MonitorController::logMessage, this,
            [this](const QString &text, bool warning) {
                m_hint->setText(text);
                m_hint->setStyleSheet(warning ? "color:#c62828" : "");
            });
    refresh();
}
// 重新拉一次数据
void MonitorDialog::refresh()
{
    m_controller->reloadRecords();
}
// 刷新规则、报警和任务
void MonitorDialog::updateView(const QVariantMap &v)
{
    const bool active = v["taskActive"].toBool();
    m_start->setEnabled(!active && v["acquiring"].toBool());
    m_finish->setEnabled(active);
    m_save->setEnabled(!active && !v["acquiring"].toBool());
    if (!m_loaded) {
        auto rules = v["rules"].toList();
        for (int i = 0; i < qMin(4, int(rules.size())); ++i) {
            auto r = ZoneRuleCodec::decode(rules[i].toMap());
            m_ruleNames[i]->setText(r.name);
            m_ruleMonitored[i]->setChecked(r.monitored);
            double values[] = {r.tempMin, r.tempMax,        r.humMin,
                               r.humMax,  r.tempHysteresis, r.humHysteresis};
            for (int c = 3; c <= 8; ++c)
                m_ruleValues[i][c - 3]->setValue(values[c - 3]);
            int seconds[] = {r.holdMs / 1000, r.recoveryMs / 1000, r.staleMs / 1000};
            for (int c = 9; c <= 11; ++c)
                m_ruleSeconds[i][c - 9]->setValue(seconds[c - 9]);
        }
        m_loaded = true;
    }
    auto alarms = v["alarms"].toList();
    const auto selectedAlarm = selectedId(m_alarms);
    m_alarms->setRowCount(0);
    for (const auto &item : alarms) {
        auto r = item.toMap();
        const bool legacy = !r["legacy_record"].isNull();
        const auto original = QJsonDocument::fromJson(r["legacy_record"].toString().toUtf8()).toVariant().toMap();
        QStringList fields = {r["id"].toString(),
                              r["name"].toString(),
                              legacy ? original["alarm_type"].toString() : r["metric"].toInt() ? "湿度" : "温度",
                              r["direction"].toInt() < 0 ? "低于下限" : r["direction"].toInt() > 0 ? "高于上限" : "未知",
                              r["value"].toString(),
                              r["raised_at"].toString(),
                              legacy ? "未知（旧版归档）" : r["ack_at"].isNull() ? "未确认" : r["ack_at"].toString(),
                              legacy ? "未知（旧版归档）" : r["recovered_at"].isNull() ? "未恢复" : r["recovered_at"].toString(),
                              r["operator"].toString(),
                              r["note"].toString(),
                              legacy ? "未知（旧版归档）" : r["simulator"].toBool() ? "模拟" : "硬件",
                              r["slave_id"].isNull() ? "未知" : r["slave_id"].toString(),
                              r["minimum"].toString(), r["maximum"].toString(),
                              legacy ? original.value("id", "无ID").toString() + " / " + original["alarm_time"].toString() : ""};
        int row = m_alarms->rowCount();
        m_alarms->insertRow(row);
        for (int c = 0; c < fields.size(); ++c)
            m_alarms->setItem(row, c, new QTableWidgetItem(fields[c]));
        m_alarms->item(row, 0)->setData(Qt::UserRole, legacy);
        if (!legacy && r["recovered_at"].isNull())
            for (int c = 0; c < fields.size(); ++c)
                m_alarms->item(row, c)->setBackground(QColor(255, 238, 224));
    }
    restoreSelection(m_alarms, selectedAlarm);
    const auto alarmPage = v["alarmPage"].toMap();
    const QSignalBlocker filterBlocker(m_alarmFilter);
    m_alarmFilter->setCurrentIndex(alarmPage.value("filter", 0).toInt());
    m_alarmPrevious->setEnabled(alarmPage["hasPrevious"].toBool());
    m_alarmNext->setEnabled(alarmPage["hasMore"].toBool());
    m_alarmPageLabel->setText(QString("第%1页 · 置顶%2条 · 历史%3条")
                                .arg(alarmPage.value("number", 1).toInt())
                                .arg(alarmPage["pinned"].toInt())
                                .arg(alarms.size() - alarmPage["pinned"].toInt()));
    if (!v.value("alarmsOk", true).toBool()) {
        m_alarmPageLabel->setText("报警查询失败，请刷新重试");
        m_alarmNext->setEnabled(false);
    }
    const auto selectedTask = selectedId(m_tasks);
    m_tasks->setRowCount(0);
    for (const auto &item : v["tasks"].toList()) {
        auto r = item.toMap();
        QStringList fields = {
            r["id"].toString(),          r["name"].toString(),
            r["started_at"].toString(),  r["ended_at"].toString(),
            r["status"].toString(),      r["simulator"].toBool() ? "模拟" : "硬件",
            r["interval_ms"].toString(), r["elapsed_ms"].toString()};
        int row = m_tasks->rowCount();
        m_tasks->insertRow(row);
        for (int c = 0; c < fields.size(); ++c)
            m_tasks->setItem(row, c, new QTableWidgetItem(fields[c]));
    }
    restoreSelection(m_tasks, selectedTask);
    const auto taskPage = v["taskPage"].toMap();
    m_taskPrevious->setEnabled(taskPage["hasPrevious"].toBool());
    m_taskNext->setEnabled(taskPage["hasMore"].toBool());
    m_taskPageLabel->setText(QString("第%1页 · %2条任务（每页最多100条）")
                               .arg(taskPage.value("number", 1).toInt())
                               .arg(m_tasks->rowCount()));
    if (!v.value("tasksOk", true).toBool()) {
        m_taskPageLabel->setText("任务查询失败，请刷新重试");
        m_taskNext->setEnabled(false);
    }
    m_hint->setText(active ? "当前有运行中的监测任务" : "业务数据已刷新");
}
