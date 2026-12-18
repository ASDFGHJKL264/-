#ifndef SENSORCONFIGDIALOG_H
#define SENSORCONFIGDIALOG_H

#include "appconfig.h"
#include <QDialog>

class QCheckBox;
class QComboBox;
class QLineEdit;
class QSpinBox;

class SensorConfigDialog final : public QDialog
{
    Q_OBJECT

  public:
    explicit SensorConfigDialog(const AppConfig &config, QWidget *parent = nullptr); // 按当前配置填表
    const AppConfig &config() const { return m_config; }

  public slots:
    void accept() override;                // 校验通过才关窗口

  private:
    AppConfig m_config; // 编辑副本，取消时不影响正在使用的配置
    struct SensorFields {
        QCheckBox *enabled;
        QLineEdit *name;
        QSpinBox *slave;
        QComboBox *type;
        QSpinBox *temperature;
        QSpinBox *humidity;
    };
    SensorFields m_fields[4];
    QCheckBox *m_simulator;                       // 用模拟器
    QSpinBox *m_interval;                         // 轮询周期
};

#endif
