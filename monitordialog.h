#pragma once
#include <QDialog>
#include <QVariantMap>
#include <array>
class MonitorController;
class QTableWidget;
class QLineEdit;
class QLabel;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QSpinBox;
class QPushButton;
class MonitorDialog final : public QDialog
{
    Q_OBJECT
  public:
    MonitorDialog(MonitorController *controller, const QList<int> &enabledZones, int intervalMs,
                  QWidget *parent = nullptr); // 建三个页签
  private:
    void updateView(const QVariantMap &view); // 刷新规则、报警和任务
    MonitorController *m_controller;          // 业务命令入口
    QTableWidget *m_alarms, *m_tasks;         // 报警表、任务表
    struct RuleFields {
        QLineEdit *name;
        QCheckBox *monitored;
        QDoubleSpinBox *tempMin, *tempMax, *humMin, *humMax;
        QDoubleSpinBox *tempHysteresis, *humHysteresis;
        QSpinBox *hold, *recovery, *stale;
    };
    RuleFields m_rules[4];
    QLineEdit *m_name;                        // 任务名称
    QLabel *m_hint;                           // 底部提示
    std::array<QCheckBox *, 4> m_participants;             // 任务参与模块
    QPushButton *m_save, *m_start, *m_finish; // 保存规则、开始任务、结束任务
    QPushButton *m_alarmPrevious, *m_alarmNext, *m_taskPrevious, *m_taskNext; // 翻页按钮
    QLabel *m_alarmPageLabel, *m_taskPageLabel; // 页码文字
    QComboBox *m_alarmFilter;                 // 报警筛选
    QList<int> m_enabled;                     // 配置里启用的模块
    int m_interval;                           // 采样间隔
    bool m_loaded = false;                    // 规则是否已经填过
};
