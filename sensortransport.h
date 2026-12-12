#pragma once
#include "appconfig.h"
#include <QObject>
#include <QModbusRtuSerialClient>

// 通信边界：生产用串口，测试可以换成假实现，上层只认这几个方法。
class SensorTransport : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    virtual bool open(const AppConfig &config) = 0;   // 按配置打开链路
    virtual void close() = 0;                         // 关闭链路
    virtual bool isReady() const = 0;                 // 链路是否可用
    virtual void read(quint64 request, const SensorConfig &sensor) = 0; // 发起一次读取
signals:
    void connected();                                 // 连上了
    void disconnected(const QString &reason);         // 断了，带原因
    void completed(quint64 request, bool ok, double temperature, double humidity,
                   const QString &error);             // 一次读取结束
};

class RtuTransport final : public SensorTransport {
    Q_OBJECT
public:
    explicit RtuTransport(QObject *parent = nullptr);
    bool open(const AppConfig &config) override;      // 打开串口，每次新建 client
    void close() override;                            // 关掉当前 client
    bool isReady() const override;                    // 串口是否真的打开了
    void read(quint64 request, const SensorConfig &sensor) override; // 发 Modbus 请求
private:
    QModbusRtuSerialClient *m_client = nullptr;       // 当前连接，重连时整个换掉
    quint64 m_generation = 0;                         // 连接代次，旧回调靠它作废
};
