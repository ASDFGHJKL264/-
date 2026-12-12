#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include "qcustomplot.h"
#include "appconfig.h"

#include <QComboBox>
#include <QDateTime>
#include <QFile>
#include <QLineEdit>
#include <QMainWindow>
#include <QPushButton>
#include <QTextEdit>
#include <QTimer>
#include <memory>

namespace Ui { class MainWindow; }

class MonitorController;
class MonitoringController;
class AsyncLogger;
class QGroupBox;
class MonitorDialog;
class QCheckBox;
class QLabel;

class MainWindow final : public QMainWindow
{
    Q_OBJECT

  public:
    explicit MainWindow(QWidget *parent = nullptr, const QString &dataDirectory = {}); // 建界面、加载配置、起后台
    ~MainWindow() override;                    // 关窗口前收掉控制器和日志

  private:
    friend class WindowLifecycleTests;
    std::unique_ptr<Ui::MainWindow> m_ui;
    void initUI();                             // 搭主界面
    void refreshPortList();                    // 刷新可用串口
    void loadConfig();                         // 读 config.ini
    bool saveConfig();                         // 保存当前参数
    AppConfig configWithSerialUi(AppConfig candidate) const; // 用界面上的串口值覆盖配置
    bool commitConfig(const AppConfig &candidate); // 校验并原子落盘
    void applyConfigToUi();                    // 把配置显示到界面
    void toggleConnect();                      // 建立连接
    void handleSample(int index, double temperature, double humidity); // 收到样本后更新读数
    void updatePlot(int index, double temperature, double humidity);   // 往曲线加点
    void updatePlotRange();                    // 按可见数据调 Y 轴
    void printLog(const QString &message, bool warning = false);       // 写界面日志和文件日志
    void initializeDataMenus();                // 建菜单
    void showSensorConfigDialog();             // 打开传感器配置
    void initializeMonitoring();               // 建后台控制器并接线
    void showMonitoring();                     // 打开区域监控窗口
    void stopAcquisition();                    // 停采集
    QString configFilePath() const;            // 配置文件路径

    QComboBox *m_cbxPort = nullptr;            // 串口选择
    QComboBox *m_cbxBaud = nullptr;            // 波特率
    QComboBox *m_cbxParity = nullptr;          // 校验位
    QComboBox *m_cbxDataBit = nullptr;         // 数据位
    QComboBox *m_cbxStopBit = nullptr;         // 停止位
    QPushButton *m_btnConnect = nullptr;       // 建立连接
    QPushButton *m_btnDisconnect = nullptr;    // 断开/取消重连
    QPushButton *m_btnSaveCfg = nullptr;       // 保存参数
    QCheckBox *m_autoReconnect = nullptr;      // 断线自动重连开关
    QLabel *m_connectionLabel = nullptr;       // 通信状态文字
    QLineEdit *m_edtHumidity[4]{};             // 四路湿度显示
    QLineEdit *m_edtTemperature[4]{};          // 四路温度显示
    QTextEdit *m_txtLog = nullptr;             // 界面日志
    QCustomPlot *m_plot = nullptr;             // 实时曲线

    QTimer *m_plotRefreshTimer = nullptr;      // 曲线刷新节流
    AppConfig m_config;                        // 当前生效配置
    QString m_dataDirectory;                   // 数据和日志目录
    MonitoringController *m_controller = nullptr; // 采集与业务协调器
    AsyncLogger *m_logger = nullptr;           // 异步文件日志
    bool m_plotPaused = false;                 // 是否暂停刷新曲线
    qint64 m_sampleSequence = 0;               // 曲线 X 轴序号
    MonitorController *m_monitor = nullptr;    // 区域监控命令入口
    QGroupBox *m_sensorBoxes[4]{};             // 四个模块的框
    QPointer<MonitorDialog> m_monitorDialog;   // 区域监控窗口
    bool m_monitorReady = false, m_taskActive = false, m_collecting = false; // 后台就绪、任务中、采集中
    bool m_businessLocked = false;             // 规则是否被锁
    bool m_linkReady = false;                  // 链路是否可用
    bool m_hasCurrentSample[4]{};              // 本连接内是否收到过样本
    QString m_linkStatus = "采集已停止";        // 连接状态文字
};

#endif
