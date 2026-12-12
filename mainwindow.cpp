#include "mainwindow.h"
#include "ui_mainwindow.h"
#include "historydialog.h"
#include "sensorconfigdialog.h"
#include "monitoringcontroller.h"
#include "asynclogger.h"
#include <QJsonDocument>
#include "monitorcontroller.h"
#include "monitordialog.h"
#include <QThread>
#include <QStatusBar>
#include <QSignalBlocker>
#include <QAbstractItemView>
#include "serialportpolicy.h"
#include <cmath>

#include <QApplication>
#include <QCheckBox>
#include <QDir>
#include <QFileDialog>
#include <QGroupBox>
#include <QLabel>
#include <QMessageBox>
#include <QMenuBar>
#include <QSerialPort>
#include <QSerialPortInfo>

namespace
{
constexpr int kSensorLimit = 4;
constexpr int kMaximumPlotPoints = 1200;
}

// 建界面、读配置、起后台
MainWindow::MainWindow(QWidget *parent, const QString &dataDirectory)
    : QMainWindow(parent), m_plotRefreshTimer(new QTimer(this)),
      m_dataDirectory(dataDirectory.isEmpty() ? QApplication::applicationDirPath() : dataDirectory)
{
    initUI();
    m_logger = new AsyncLogger(m_dataDirectory + "/logs", this);
    connect(m_logger, &AsyncLogger::error, this, [this](const QString &error) {
        m_txtLog->append(error.toHtmlEscaped());
    });
    loadConfig();
    refreshPortList();
    applyConfigToUi();
    initializeDataMenus();
    initializeMonitoring();

    auto *portTimer = new QTimer(this);
    portTimer->setInterval(1000);
    connect(portTimer, &QTimer::timeout, this, &MainWindow::refreshPortList);
    portTimer->start();

    m_plotRefreshTimer->setInterval(100);
    connect(m_plotRefreshTimer, &QTimer::timeout, this, [this] {
        if (!m_plotPaused && m_plot->plottableCount() > 0)
            m_plot->replot(QCustomPlot::rpQueuedReplot);
    });
    m_plotRefreshTimer->start();

    connect(m_btnConnect, &QPushButton::clicked, this, [this] {
        if (!m_collecting)
            toggleConnect();
    });
    connect(m_btnDisconnect, &QPushButton::clicked, this, &MainWindow::stopAcquisition);
    connect(m_btnSaveCfg, &QPushButton::clicked, this, &MainWindow::saveConfig);
}

// 建菜单和动作
void MainWindow::initializeDataMenus()
{
    auto *sensorConfigAction = m_ui->sensorConfigAction;
    connect(sensorConfigAction, &QAction::triggered, this, &MainWindow::showSensorConfigDialog);

    auto *historyAction = m_ui->openHistoryQuery;
    connect(historyAction, &QAction::triggered, this, [this] {
        auto *dialog = new HistoryDialog(m_dataDirectory + "/data/environment.db", this);
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->show();
    });
}

// 打开传感器配置窗口
void MainWindow::showSensorConfigDialog()
{
    if (m_businessLocked) {
        QMessageBox::information(this, "配置已锁定",
                                 "请先结束任务并使未恢复报警恢复，再修改传感器映射。");
        return;
    }
    if (m_collecting) {
        QMessageBox::information(this, "传感器配置", "请先断开连接，再修改传感器配置。");
        return;
    }

    SensorConfigDialog dialog(m_config, this);
    if (dialog.exec() != QDialog::Accepted)
        return;

    auto candidate = m_config;
    dialog.applyTo(candidate);
    candidate = configWithSerialUi(candidate);
    if (!commitConfig(candidate))
        return;
    refreshPortList();
    if (m_monitorDialog)
        m_monitorDialog->close();
    applyConfigToUi();
    printLog("传感器配置已更新。重新建立连接后将按新配置轮询。");
}

// 关窗口前收掉控制器和日志
MainWindow::~MainWindow()
{
    m_plotRefreshTimer->stop();
    if (m_monitorDialog) delete m_monitorDialog.data();
    if (m_controller) {
        m_controller->shutdown();
        printLog("采集统计：" + QString::fromUtf8(QJsonDocument::fromVariant(m_controller->metrics()).toJson(QJsonDocument::Compact)));
        delete m_controller;
        m_controller = nullptr;
    }
}

// 搭主界面和曲线
void MainWindow::initUI()
{
    m_ui = std::make_unique<Ui::MainWindow>();
    m_ui->setupUi(this);
    auto &ui = *m_ui;
    m_cbxPort = ui.portCombo;
    m_cbxBaud = ui.baudCombo;
    m_cbxParity = ui.parityCombo;
    m_cbxDataBit = ui.dataBitsCombo;
    m_cbxStopBit = ui.stopBitsCombo;
    m_btnConnect = ui.connectButton;
    m_btnDisconnect = ui.disconnectButton;
    m_btnSaveCfg = ui.saveConfigButton;
    m_autoReconnect = ui.autoReconnect;
    m_connectionLabel = ui.connectionState;
    m_txtLog = ui.logText;
    m_plot = ui.realtimePlot;
    m_sensorBoxes[0] = ui.sensorBox1;
    m_edtHumidity[0] = ui.humidityEdit1;
    m_edtTemperature[0] = ui.temperatureEdit1;
    m_sensorBoxes[1] = ui.sensorBox2;
    m_edtHumidity[1] = ui.humidityEdit2;
    m_edtTemperature[1] = ui.temperatureEdit2;
    m_sensorBoxes[2] = ui.sensorBox3;
    m_edtHumidity[2] = ui.humidityEdit3;
    m_edtTemperature[2] = ui.temperatureEdit3;
    m_sensorBoxes[3] = ui.sensorBox4;
    m_edtHumidity[3] = ui.humidityEdit4;
    m_edtTemperature[3] = ui.temperatureEdit4;
    m_txtLog->document()->setMaximumBlockCount(1000);

    m_plot->xAxis->setLabel("采样序号");
    m_plot->yAxis->setLabel("温度/湿度");
    m_plot->legend->setVisible(true);
    m_plot->axisRect()->insetLayout()->take(m_plot->legend);
    m_plot->plotLayout()->addElement(1, 0, m_plot->legend);
    m_plot->legend->setFillOrder(QCPLayoutGrid::foRowsFirst);
    m_plot->legend->setWrap(2);
    m_plot->legend->setBorderPen(Qt::NoPen);
    m_plot->plotLayout()->setRowStretchFactor(1, 0.001);
    const QColor temperatureColors[4] = {Qt::red, Qt::blue, Qt::green, Qt::magenta};
    const QColor humidityColors[4] = {Qt::darkRed, Qt::darkBlue, Qt::darkGreen, Qt::darkMagenta};
    for (int i = 0; i < kSensorLimit; ++i) {
        m_plot->addGraph();
        m_plot->graph(i * 2)->setName(QString("模块%1 温度").arg(i + 1));
        m_plot->graph(i * 2)->setPen(QPen(temperatureColors[i], 2));
        m_plot->addGraph();
        m_plot->graph(i * 2 + 1)->setName(QString("模块%1 湿度").arg(i + 1));
        m_plot->graph(i * 2 + 1)->setPen(QPen(humidityColors[i], 1, Qt::DashLine));
    }

    auto *pauseButton = ui.pausePlotButton;
    auto *exportButton = ui.exportPlotButton;
    connect(pauseButton, &QPushButton::clicked, this, [this, pauseButton] {
        m_plotPaused = !m_plotPaused;
        pauseButton->setText(m_plotPaused ? "恢复曲线" : "暂停曲线");
    });
    connect(exportButton, &QPushButton::clicked, this, [this] {
        const QString path = QFileDialog::getSaveFileName(this, "保存曲线图片", "温湿度曲线.png",
                                                          "PNG 图片 (*.png);;JPG 图片 (*.jpg)");
        if (!path.isEmpty()) {
            const bool ok = path.endsWith(".jpg", Qt::CaseInsensitive)
                                ? m_plot->saveJpg(path, 1200, 600)
                                : m_plot->savePng(path, 1200, 600);
            printLog(ok ? QString("曲线图片已保存：%1").arg(path) : "曲线图片保存失败", !ok);
        }
    });

}

// 拼出配置文件路径
QString MainWindow::configFilePath() const
{
    return m_dataDirectory + "/config.ini";
}

// 从 INI 读配置
void MainWindow::loadConfig()
{
    m_config = ConfigStore::load(configFilePath());
    printLog("配置已加载：" + configFilePath());
}

// 把配置显示到界面
void MainWindow::applyConfigToUi()
{
    m_cbxBaud->setCurrentText(QString::number(m_config.baud));
    m_cbxParity->setCurrentText(m_config.parity);
    m_cbxDataBit->setCurrentText(QString::number(m_config.dataBits));
    m_cbxStopBit->setCurrentText(QString::number(m_config.stopBits));
    m_autoReconnect->setChecked(m_config.autoReconnect);
    for (int i = 0; i < kSensorLimit; ++i) {
        const bool enabled = m_config.sensors[i].enabled;
        m_plot->graph(i * 2)->setVisible(enabled);
        m_plot->graph(i * 2 + 1)->setVisible(enabled);
        if (!enabled || !m_collecting) {
            m_edtTemperature[i]->setText("--");
            m_edtHumidity[i]->setText("--");
        }
    }
    updatePlotRange();
}

// 用界面上的串口值覆盖配置
AppConfig MainWindow::configWithSerialUi(AppConfig candidate) const
{
    QStringList availablePorts;
    for (const auto &port : QSerialPortInfo::availablePorts())
        availablePorts.append(port.portName());
    candidate.port = SerialPortPolicy::savedPort(
        availablePorts, m_cbxPort->currentData().toString(), m_config.port,
        candidate.simulatorEnabled);
    candidate.baud = m_cbxBaud->currentText().toInt();
    candidate.parity = m_cbxParity->currentText();
    candidate.dataBits = m_cbxDataBit->currentText().toInt();
    candidate.stopBits = m_cbxStopBit->currentText().toInt();
    candidate.autoReconnect = m_autoReconnect->isChecked();
    return candidate;
}

// 校验后原子保存配置
bool MainWindow::commitConfig(const AppConfig &candidate)
{
    QString error;
    if (!ConfigStore::validate(candidate, &error)) {
        QMessageBox::warning(this, "配置无效", error);
        return false;
    }
    if (!ConfigStore::save(configFilePath(), candidate, &error)) {
        QMessageBox::warning(this, "保存失败", error + "。本次修改未生效，仍使用原配置。");
        return false;
    }
    m_config = candidate;
    return true;
}

// 保存界面上的参数
bool MainWindow::saveConfig()
{
    if (m_taskActive || m_collecting) {
        QMessageBox::information(this, "任务运行中", "请先结束任务并停止采集，再保存参数。");
        return false;
    }
    if (!commitConfig(configWithSerialUi(m_config)))
        return false;
    printLog("当前参数已保存。");
    return true;
}

// 刷新可用串口列表
void MainWindow::refreshPortList()
{
    if (m_collecting ||
        m_cbxPort->view()->isVisible())
        return;

    QStringList ports;
    for (const auto &port : QSerialPortInfo::availablePorts())
        ports.append(port.portName());
    ports.removeDuplicates();
    ports.sort(Qt::CaseInsensitive);

    QStringList expected = ports;
    if (m_config.simulatorEnabled)
        expected.append("SIMULATOR");
    else if (expected.isEmpty())
        expected.append(QString());

    QStringList displayed;
    for (int i = 0; i < m_cbxPort->count(); ++i)
        displayed.append(m_cbxPort->itemData(i).toString());
    const QString selected = SerialPortPolicy::preferred(
        ports, m_cbxPort->currentData().toString(), m_config.port,
        m_config.simulatorEnabled);
    if (displayed == expected && m_cbxPort->currentData().toString() == selected)
        return;

    const QSignalBlocker blocker(m_cbxPort);
    if (displayed != expected) {
        m_cbxPort->clear();
        for (const auto &port : ports)
            m_cbxPort->addItem(port, port);
        if (m_config.simulatorEnabled)
            m_cbxPort->addItem("模拟器", "SIMULATOR");
        else if (ports.isEmpty())
            m_cbxPort->addItem("未检测到串口", "");
    }
    m_cbxPort->setCurrentIndex(m_cbxPort->findData(selected));
}

// 按界面参数建立连接
void MainWindow::toggleConnect()
{
    if (m_collecting) {
        stopAcquisition();
        return;
    }
    auto config = m_config;
    config.port = m_cbxPort->currentData().toString();
    config.baud = m_cbxBaud->currentText().toInt();
    config.parity = m_cbxParity->currentText();
    config.dataBits = m_cbxDataBit->currentText().toInt();
    config.stopBits = m_cbxStopBit->currentText().toInt();
    config.autoReconnect = m_autoReconnect->isChecked();
    m_controller->start(config);
}

// 收到样本后更新读数
void MainWindow::handleSample(int index, double temperature, double humidity)
{
    if (!m_collecting || !m_linkReady || index < 0 || index >= kSensorLimit)
        return;
    m_hasCurrentSample[index] = true;
    m_edtTemperature[index]->setText(QString::number(temperature, 'f', 1));
    m_edtHumidity[index]->setText(QString::number(humidity, 'f', 1));
    updatePlot(index, temperature, humidity);
}

// 建后台控制器并接线
void MainWindow::initializeMonitoring()
{
    m_controller = new MonitoringController(m_dataDirectory + "/data/environment.db", m_config, this);
    m_monitor = m_controller->monitor();
    connect(m_controller, &MonitoringController::logMessage, this, &MainWindow::printLog);
    connect(m_controller, &MonitoringController::ready, this, [this](bool ok) {
        m_monitorReady = ok;
        m_btnConnect->setEnabled(ok && !m_collecting);
    });
    m_btnConnect->setEnabled(false);
    m_btnDisconnect->setEnabled(false);
    connect(m_controller, &MonitoringController::connectionStateChanged, this,
            [this](AcquisitionController::ConnectionState state) {
        m_linkReady = state == AcquisitionController::Connected;
        switch (state) {
        case AcquisitionController::Stopped: m_linkStatus = "采集已停止"; break;
        case AcquisitionController::Connecting: m_linkStatus = "连接中"; break;
        case AcquisitionController::Connected: m_linkStatus = "已连接，等待数据"; break;
        case AcquisitionController::Reconnecting: m_linkStatus = "等待重连"; break;
        }
        m_connectionLabel->setText("通信状态：" + m_linkStatus);
        for (int i = 0; i < kSensorLimit; ++i) {
            m_hasCurrentSample[i] = false;
            m_edtTemperature[i]->setText("--");
            m_edtHumidity[i]->setText("--");
            m_sensorBoxes[i]->setTitle(QString("模块%1 · %2 · %3").arg(i + 1)
                .arg(m_config.sensors[i].name,
                     m_config.sensors[i].enabled ? m_linkStatus : "未启用"));
        }
    });
    connect(m_controller, &MonitoringController::sampleReady, this, &MainWindow::handleSample);
    connect(m_controller, &MonitoringController::sessionChanged, this, [this](bool active) {
        m_collecting = active;
        m_btnConnect->setEnabled(m_monitorReady && !active);
        m_btnDisconnect->setEnabled(active);
        m_btnDisconnect->setText(active ? "断开 / 取消重连" : "断开连接");
        m_autoReconnect->setEnabled(!active);
        for (auto *box : {m_cbxPort, m_cbxBaud, m_cbxParity, m_cbxDataBit, m_cbxStopBit})
            box->setEnabled(!active);
        m_btnSaveCfg->setEnabled(!active);
        if (!active) for (int i = 0; i < 4; ++i) {
            m_edtTemperature[i]->setText("--"); m_edtHumidity[i]->setText("--");
        }
    });
    auto *metricsTimer = new QTimer(this);
    connect(metricsTimer, &QTimer::timeout, this, [this] {
        const auto m = m_controller->metrics();
        const auto link = m["connectionState"].toString();
        m_connectionLabel->setText(QString("通信状态：%1 · 重连尝试 %2 / 成功 %3 · 离线 %4 秒")
            .arg(link).arg(m["reconnectAttempts"].toULongLong())
            .arg(m["reconnectSuccesses"].toULongLong())
            .arg(m["offlineMs"].toLongLong() / 1000));
        statusBar()->showMessage(QString("%1 · 读取成功 %2 / 失败 %3 · 待存储 %4/64 · 保存 %5 / 失败 %6 · 日志丢弃 %7")
            .arg(link)
            .arg(m["successfulReads"].toULongLong()).arg(m["failedReads"].toULongLong())
            .arg(m["pending"].toInt()).arg(m["saved"].toULongLong())
            .arg(m["storageFailed"].toULongLong()).arg(m_logger->dropped()));
    });
    metricsTimer->start(1000);

    connect(m_monitor, &MonitorController::configurationLocked, this, [this](bool locked) {
        m_businessLocked = locked;
    });

    connect(m_monitor, &MonitorController::taskChanged, this,
            [this](bool active, const QString &name) {
                m_taskActive = active;
                statusBar()->showMessage(active ? "监测任务运行中：" + name : "无运行中的监测任务");
            });
    connect(m_monitor, &MonitorController::statusReady, this,
            [this](int i, const QString &name, const QString &state, bool dataValid) {
                const bool enabled = m_config.sensors[i].enabled;
                const QString shown = !enabled ? "未启用" : !m_collecting ? "采集已停止"
                    : !m_linkReady ? m_linkStatus : !m_hasCurrentSample[i] ? "等待数据" : state;
                m_sensorBoxes[i]->setTitle(QString("模块%1 · %2 · %3").arg(i + 1).arg(name, shown));
                if (!enabled || !m_collecting || !m_linkReady || !m_hasCurrentSample[i]
                    || !dataValid) {
                    m_edtTemperature[i]->setText("--");
                    m_edtHumidity[i]->setText("--");
                }
            });

    auto *action = m_ui->openMonitoringAction;
    connect(action, &QAction::triggered, this, &MainWindow::showMonitoring);
}

// 打开区域监控窗口
void MainWindow::showMonitoring()
{
    if (!m_monitorReady) {
        QMessageBox::information(this, "业务模块", "后台数据库尚未就绪，请查看日志。");
        return;
    }
    if (m_monitorDialog) {
        m_monitorDialog->show();
        m_monitorDialog->raise();
        m_monitorDialog->activateWindow();
        return;
    }
    QList<int> enabled;
    for (int i = 0; i < 4; ++i)
        if (m_config.sensors[i].enabled)
            enabled.append(i);
    m_monitorDialog = new MonitorDialog(m_monitor, enabled, m_config.pollIntervalMs, this);
    m_monitorDialog->setAttribute(Qt::WA_DeleteOnClose);
    m_monitorDialog->show();
}

// 停采集
void MainWindow::stopAcquisition()
{
    if (m_controller)
        m_controller->stop();
}

// 往实时曲线加点
void MainWindow::updatePlot(int index, double temperature, double humidity)
{
    if (index < 0 || index >= kSensorLimit || !std::isfinite(temperature)
        || !std::isfinite(humidity) || temperature < -100 || temperature > 200
        || humidity < 0 || humidity > 100)
        return;
    const double key = ++m_sampleSequence;
    m_plot->graph(index * 2)->addData(key, temperature);
    m_plot->graph(index * 2 + 1)->addData(key, humidity);
    const double oldestKey = qMax(0.0, key - kMaximumPlotPoints + 1.0);
    m_plot->graph(index * 2)->data()->removeBefore(oldestKey);
    m_plot->graph(index * 2 + 1)->data()->removeBefore(oldestKey);
    m_plot->xAxis->setRange(qMax(0.0, key - 200.0), key + 5.0);
    updatePlotRange();
}

// 按可见数据调 Y 轴
void MainWindow::updatePlotRange()
{
    double minimum = -30.0, maximum = 100.0;
    bool hasData = false;
    for (int i = 0; i < m_plot->graphCount(); ++i) {
        const auto *graph = m_plot->graph(i);
        if (!graph->visible())
            continue;
        bool found = false;
        const auto range = graph->getValueRange(found, QCP::sdBoth, m_plot->xAxis->range());
        if (!found || !std::isfinite(range.lower) || !std::isfinite(range.upper))
            continue;
        hasData = true;
        minimum = qMin(minimum, range.lower);
        maximum = qMax(maximum, range.upper);
    }
    const double padding = hasData ? qMax(1.0, (maximum - minimum) * 0.05) : 0.0;
    m_plot->yAxis->setRange(minimum - padding, maximum + padding);
}

// 写界面日志和文件日志
void MainWindow::printLog(const QString &message, bool warning)
{
    const QString timestamp = QDateTime::currentDateTime().toString("yyyy-MM-dd hh:mm:ss.zzz");
    const QString line = QString("[%1] %2").arg(timestamp, message);
    if (m_txtLog) {
        const QString escaped = line.toHtmlEscaped();
        m_txtLog->append(warning ? QString("<span style=\"color:#c62828;\">%1</span>").arg(escaped)
                                 : escaped);
    }
    if (m_logger) m_logger->append(line);
}
