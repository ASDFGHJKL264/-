#pragma once
#include <QString>

struct SensorConfig {
    bool enabled = false;           // 这一路是否参与采集
    QString name;                   // 显示名称，也会写进历史记录
    int slaveId = 1;                // Modbus 从站地址，1–247
    bool useInputRegisters = false; // true 读输入寄存器，false 读保持寄存器
    int temperatureRegister = 0;    // 温度值所在的寄存器地址
    int humidityRegister = 1;       // 湿度值所在的寄存器地址
};

struct AppConfig {
    QString port = "COM1";          // 串口名，例如 COM3
    int baud = 9600;                // 波特率
    int dataBits = 8;               // 数据位
    QString parity = "无校验";       // 校验方式：无/奇/偶
    int stopBits = 1;               // 停止位
    int pollIntervalMs = 500;       // 四路轮完一遍的目标时长
    bool simulatorEnabled = false;  // 用模拟数据代替真实设备
    bool autoReconnect = true;      // 意外断线后自动重连原端口
    double temperatureMin = -20.0, temperatureMax = 60.0; // 温度报警上下限
    double humidityMin = 10.0, humidityMax = 90.0;        // 湿度报警上下限
    SensorConfig sensors[4];        // 四路模块的配置
};

class ConfigStore {
public:
    static AppConfig load(const QString &path);                                     // 读 INI，缺项用默认值
    static bool save(const QString &path, const AppConfig &config, QString *error); // 校验后原子替换文件
    static QString sensorError(const AppConfig &config);
    static bool validate(const AppConfig &config, QString *error);                  // 检查端口、周期和寄存器映射
};
