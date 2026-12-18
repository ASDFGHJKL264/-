#include "sensorconfigdialog.h"
#include "ui_sensorconfigdialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>

// 按当前配置填表
SensorConfigDialog::SensorConfigDialog(const AppConfig &config, QWidget *parent)
    : QDialog(parent), m_config(config)
{
    Ui::SensorConfigDialog ui;
    ui.setupUi(this);
    m_fields[0] = {ui.sensorEnabled1, ui.sensorName1, ui.slaveId1, ui.registerType1,
                   ui.temperatureRegister1, ui.humidityRegister1};
    m_fields[1] = {ui.sensorEnabled2, ui.sensorName2, ui.slaveId2, ui.registerType2,
                   ui.temperatureRegister2, ui.humidityRegister2};
    m_fields[2] = {ui.sensorEnabled3, ui.sensorName3, ui.slaveId3, ui.registerType3,
                   ui.temperatureRegister3, ui.humidityRegister3};
    m_fields[3] = {ui.sensorEnabled4, ui.sensorName4, ui.slaveId4, ui.registerType4,
                   ui.temperatureRegister4, ui.humidityRegister4};
    m_simulator = ui.simulatorCheck;
    m_interval = ui.pollInterval;
    m_simulator->setChecked(config.simulatorEnabled);
    m_interval->setValue(config.pollIntervalMs);
    for (int i = 0; i < 4; ++i) {
        const auto &fields = m_fields[i];
        const auto &sensor = config.sensors[i];
        fields.enabled->setChecked(sensor.enabled);
        fields.name->setText(sensor.name);
        fields.slave->setValue(sensor.slaveId);
        fields.type->setItemData(0, false);
        fields.type->setItemData(1, true);
        fields.type->setCurrentIndex(sensor.useInputRegisters ? 1 : 0);
        fields.temperature->setValue(sensor.temperatureRegister);
        fields.humidity->setValue(sensor.humidityRegister);
    }
    ui.buttonBox->button(QDialogButtonBox::Save)->setText("保存");
    ui.buttonBox->button(QDialogButtonBox::Cancel)->setText("取消");
}

// 确认时只读一次表单，主窗口保存同一份通过校验的配置。
void SensorConfigDialog::accept()
{
    m_config.simulatorEnabled = m_simulator->isChecked();
    m_config.pollIntervalMs = m_interval->value();
    for (int i = 0; i < 4; ++i) {
        const auto &fields = m_fields[i];
        auto &sensor = m_config.sensors[i];
        sensor.enabled = fields.enabled->isChecked();
        sensor.name = fields.name->text().trimmed();
        if (sensor.name.isEmpty())
            sensor.name = QString("温湿度模块%1").arg(i + 1);
        sensor.slaveId = fields.slave->value();
        sensor.useInputRegisters = fields.type->currentData().toBool();
        sensor.temperatureRegister = fields.temperature->value();
        sensor.humidityRegister = fields.humidity->value();
    }
    const auto error = ConfigStore::sensorError(m_config);
    if (!error.isEmpty()) {
        QMessageBox::warning(this, "配置无效", error);
        return;
    }
    QDialog::accept();
}
