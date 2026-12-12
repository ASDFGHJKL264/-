#include "sensorconfigdialog.h"
#include "ui_sensorconfigdialog.h"

#include "appconfig.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSet>
#include <QSpinBox>

// 按当前配置填表
SensorConfigDialog::SensorConfigDialog(const AppConfig &config, QWidget *parent) : QDialog(parent)
{
    Ui::SensorConfigDialog ui;
    ui.setupUi(this);
    m_enabledEdits[0] = ui.sensorEnabled1; m_enabledEdits[1] = ui.sensorEnabled2;
    m_enabledEdits[2] = ui.sensorEnabled3; m_enabledEdits[3] = ui.sensorEnabled4;
    m_nameEdits[0] = ui.sensorName1; m_nameEdits[1] = ui.sensorName2;
    m_nameEdits[2] = ui.sensorName3; m_nameEdits[3] = ui.sensorName4;
    m_slaveEdits[0] = ui.slaveId1; m_slaveEdits[1] = ui.slaveId2;
    m_slaveEdits[2] = ui.slaveId3; m_slaveEdits[3] = ui.slaveId4;
    m_typeEdits[0] = ui.registerType1; m_typeEdits[1] = ui.registerType2;
    m_typeEdits[2] = ui.registerType3; m_typeEdits[3] = ui.registerType4;
    m_temperatureEdits[0] = ui.temperatureRegister1; m_temperatureEdits[1] = ui.temperatureRegister2;
    m_temperatureEdits[2] = ui.temperatureRegister3; m_temperatureEdits[3] = ui.temperatureRegister4;
    m_humidityEdits[0] = ui.humidityRegister1; m_humidityEdits[1] = ui.humidityRegister2;
    m_humidityEdits[2] = ui.humidityRegister3; m_humidityEdits[3] = ui.humidityRegister4;
    m_simulator = ui.simulatorCheck;
    m_interval = ui.pollInterval;
    m_simulator->setChecked(config.simulatorEnabled);
    m_interval->setValue(config.pollIntervalMs);
    for (int i = 0; i < SensorLimit; ++i) {
        const auto &sensor = config.sensors[i];
        m_enabledEdits[i]->setChecked(sensor.enabled);
        m_nameEdits[i]->setText(sensor.name);
        m_slaveEdits[i]->setValue(sensor.slaveId);
        m_typeEdits[i]->setItemData(0, false);
        m_typeEdits[i]->setItemData(1, true);
        m_typeEdits[i]->setCurrentIndex(sensor.useInputRegisters ? 1 : 0);
        m_temperatureEdits[i]->setValue(sensor.temperatureRegister);
        m_humidityEdits[i]->setValue(sensor.humidityRegister);
    }
    ui.buttonBox->button(QDialogButtonBox::Save)->setText("保存");
    ui.buttonBox->button(QDialogButtonBox::Cancel)->setText("取消");
}

// 把界面值写回配置
void SensorConfigDialog::applyTo(AppConfig &config) const
{
    config.simulatorEnabled = m_simulator->isChecked();
    config.pollIntervalMs = m_interval->value();
    for (int i = 0; i < SensorLimit; ++i) {
        auto &sensor = config.sensors[i];
        sensor.enabled = m_enabledEdits[i]->isChecked();
        sensor.name = m_nameEdits[i]->text().trimmed();
        if (sensor.name.isEmpty())
            sensor.name = QString("温湿度模块%1").arg(i + 1);
        sensor.slaveId = m_slaveEdits[i]->value();
        sensor.useInputRegisters = m_typeEdits[i]->currentData().toBool();
        sensor.temperatureRegister = m_temperatureEdits[i]->value();
        sensor.humidityRegister = m_humidityEdits[i]->value();
    }
}

// 检查地址和寄存器跨度
bool SensorConfigDialog::validateInput(QString *errorMessage) const
{
    int enabledCount = 0;
    QSet<int> addresses;
    for (int i = 0; i < SensorLimit; ++i) {
        if (!m_enabledEdits[i]->isChecked())
            continue;
        ++enabledCount;
        const int slaveId = m_slaveEdits[i]->value();
        if (addresses.contains(slaveId)) {
            *errorMessage = "启用的传感器不能使用重复站地址。";
            return false;
        }
        addresses.insert(slaveId);
        if (qAbs(m_temperatureEdits[i]->value() - m_humidityEdits[i]->value()) >= 125) {
            *errorMessage = QString("模块%1的温湿度寄存器跨度超过Modbus单次读取上限。").arg(i + 1);
            return false;
        }
    }
    if (enabledCount == 0) {
        *errorMessage = "至少要启用一个传感器。";
        return false;
    }
    return true;
}

// 校验通过才关窗口
void SensorConfigDialog::accept()
{
    QString error;
    if (!validateInput(&error)) {
        QMessageBox::warning(this, "配置无效", error);
        return;
    }
    QDialog::accept();
}
