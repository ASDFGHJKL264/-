#ifndef SENSORCONFIGDIALOG_H
#define SENSORCONFIGDIALOG_H

#include <QDialog>

class AppConfig;
class QCheckBox;
class QComboBox;
class QLineEdit;
class QSpinBox;

class SensorConfigDialog final : public QDialog
{
    Q_OBJECT

  public:
    explicit SensorConfigDialog(const AppConfig &config, QWidget *parent = nullptr); // 按当前配置填表
    void applyTo(AppConfig &config) const; // 把界面值写回配置

  public slots:
    void accept() override;                // 校验通过才关窗口

  private:
    bool validateInput(QString *errorMessage) const; // 检查地址和寄存器跨度
    static constexpr int SensorLimit = 4;  // 固定四路
    QCheckBox *m_enabledEdits[SensorLimit]{};     // 启用开关
    QLineEdit *m_nameEdits[SensorLimit]{};        // 模块名称
    QSpinBox *m_slaveEdits[SensorLimit]{};        // 从站地址
    QComboBox *m_typeEdits[SensorLimit]{};        // 03 或 04 寄存器
    QSpinBox *m_temperatureEdits[SensorLimit]{};  // 温度寄存器
    QSpinBox *m_humidityEdits[SensorLimit]{};     // 湿度寄存器
    QCheckBox *m_simulator;                       // 用模拟器
    QSpinBox *m_interval;                         // 轮询周期
};

#endif
