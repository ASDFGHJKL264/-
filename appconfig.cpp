#include "appconfig.h"
#include <QSettings>
#include <QFile>
#include <QSaveFile>
#include <QTemporaryDir>
#include <QSet>
#include <cmath>
// 读 INI，缺项用默认值
AppConfig ConfigStore::load(const QString &path)
{
    AppConfig config;
    QSettings settings(path, QSettings::IniFormat);
    config.port = settings.value("Serial/port", "COM1").toString();
    config.baud = settings.value("Serial/baud", 9600).toInt();
    config.dataBits = settings.value("Serial/databits", 8).toInt();
    config.parity = settings.value("Serial/parity", "无校验").toString();
    config.stopBits = settings.value("Serial/stopbits", 1).toInt();
    config.pollIntervalMs =
        qBound(100, settings.value("Acquisition/intervalMs", 500).toInt(), 60000);
    config.simulatorEnabled = settings.value("Acquisition/simulator", false).toBool();
    config.autoReconnect = settings.value("Acquisition/autoReconnect", true).toBool();
    config.temperatureMin = settings.value("Alarm/tempMin", -20.0).toDouble();
    config.temperatureMax = settings.value("Alarm/tempMax", 60.0).toDouble();
    config.humidityMin = settings.value("Alarm/humMin", 10.0).toDouble();
    config.humidityMax = settings.value("Alarm/humMax", 90.0).toDouble();

    for (int i = 0; i < 4; ++i) {
        const QString prefix = QString("Sensor%1/").arg(i + 1);
        auto &sensor = config.sensors[i];
        sensor.enabled = settings.value(prefix + "enabled", i == 0).toBool();
        sensor.name = settings.value(prefix + "name", QString("模块%1").arg(i + 1)).toString();
        sensor.slaveId = settings.value(prefix + "slaveId", i + 1).toInt();
        sensor.useInputRegisters = settings.value(prefix + "useInputReg", false).toBool();
        sensor.temperatureRegister = settings.value(prefix + "tempAddr", 0).toInt();
        sensor.humidityRegister = settings.value(prefix + "humAddr", 1).toInt();
    }
    return config;
}
// 检查串口、周期和寄存器映射
bool ConfigStore::validate(const AppConfig &config, QString *errorMessage)
{
    QString ignored;
    if (!errorMessage) errorMessage = &ignored;
    if (config.pollIntervalMs < 100 || config.pollIntervalMs > 60000
        || (!config.simulatorEnabled && (config.port.trimmed().isEmpty() || config.port == "SIMULATOR"))
        || !std::isfinite(config.temperatureMin) || !std::isfinite(config.temperatureMax)
        || !std::isfinite(config.humidityMin) || !std::isfinite(config.humidityMax)
        || config.temperatureMin < -100 || config.temperatureMax > 200
        || config.humidityMin < 0 || config.humidityMax > 100) {
        *errorMessage = "采集周期、串口或报警范围无效";
        return false;
    }
    if (config.temperatureMin >= config.temperatureMax ||
        config.humidityMin >= config.humidityMax) {
        *errorMessage = "报警下限必须小于上限。";
        return false;
    }
    const auto error = sensorError(config);
    if (error.isEmpty())
        return true;
    *errorMessage = error;
    return false;
}

QString ConfigStore::sensorError(const AppConfig &config)
{
    QSet<int> addresses;
    for (int i = 0; i < 4; ++i) {
        const auto &sensor = config.sensors[i];
        if (!sensor.enabled)
            continue;
        if (sensor.slaveId < 1 || sensor.slaveId > 247)
            return "从机地址必须在 1～247 之间。";
        if (addresses.contains(sensor.slaveId))
            return "启用的传感器不能使用重复从机地址。";
        addresses.insert(sensor.slaveId);
        if (sensor.temperatureRegister < 0 || sensor.humidityRegister < 0 ||
            sensor.temperatureRegister > 65535 || sensor.humidityRegister > 65535)
            return QString("模块%1的寄存器地址无效。").arg(i + 1);
        if (qAbs(sensor.temperatureRegister - sensor.humidityRegister) >= 125)
            return QString("模块%1的温湿度寄存器跨度超过Modbus单次读取上限。").arg(i + 1);
    }
    if (addresses.isEmpty())
        return "至少要启用一个传感器。";
    return {};
}

// 先写临时文件，再原子替换
bool ConfigStore::save(const QString &path, const AppConfig &config, QString *error)
{
    if (!validate(config, error))
        return false;
    const auto fail = [error](const QString &message)
    {
        if (error)
            *error = message;
        return false;
    };
    QTemporaryDir stagingDirectory;
    if (!stagingDirectory.isValid())
        return fail("无法创建配置暂存目录");
    const auto stagingPath = stagingDirectory.filePath("config.ini");
    {
        QSettings settings(stagingPath, QSettings::IniFormat);
        // 在新文件中一次写入全部配置，保留其他模块的键。
        if (QFile::exists(path)) {
            QSettings original(path, QSettings::IniFormat);
            for (const auto &key : original.allKeys())
                settings.setValue(key, original.value(key));
            if (original.status() != QSettings::NoError)
                return fail("原配置读取失败：" + path);
        }
        settings.setValue("Serial/port", config.port);
        settings.setValue("Serial/baud", config.baud);
        settings.setValue("Serial/databits", config.dataBits);
        settings.setValue("Serial/parity", config.parity);
        settings.setValue("Serial/stopbits", config.stopBits);
        settings.setValue("Acquisition/intervalMs", config.pollIntervalMs);
        settings.setValue("Acquisition/simulator", config.simulatorEnabled);
        settings.setValue("Acquisition/autoReconnect", config.autoReconnect);
        settings.setValue("Alarm/tempMin", config.temperatureMin);
        settings.setValue("Alarm/tempMax", config.temperatureMax);
        settings.setValue("Alarm/humMin", config.humidityMin);
        settings.setValue("Alarm/humMax", config.humidityMax);
        for (int i = 0; i < 4; ++i)
        {
            const QString prefix = QString("Sensor%1/").arg(i + 1);
            const auto &sensor = config.sensors[i];
            settings.setValue(prefix + "enabled", sensor.enabled);
            settings.setValue(prefix + "name", sensor.name);
            settings.setValue(prefix + "slaveId", sensor.slaveId);
            settings.setValue(prefix + "useInputReg", sensor.useInputRegisters);
            settings.setValue(prefix + "tempAddr", sensor.temperatureRegister);
            settings.setValue(prefix + "humAddr", sensor.humidityRegister);
        }
        settings.sync();
        if (settings.status() != QSettings::NoError)
            return fail("配置序列化失败");
    }
    QFile serialized(stagingPath);
    if (!serialized.open(QIODevice::ReadOnly))
        return fail("配置暂存读取失败：" + serialized.errorString());
    const auto bytes = serialized.readAll();
    if (serialized.error() != QFile::NoError)
        return fail("配置暂存读取失败：" + serialized.errorString());
    serialized.close();
    QSaveFile destination(path);
    destination.setDirectWriteFallback(false);
    if (!destination.open(QIODevice::WriteOnly) || destination.write(bytes) != bytes.size() ||
        !destination.commit())
        return fail("配置写入失败：" + destination.errorString());
    return true;
}
