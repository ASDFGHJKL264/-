#include "historydialog.h"
#include "monitorservice.h"
#include "zonerulecodec.h"

#include <QComboBox>
#include <QDateTime>
#include <QFontDatabase>
#include <QFontMetricsF>
#include <QPushButton>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTimeZone>
#include <QUuid>
#include <QtTest>
#include <cmath>
#include <limits>

namespace {
struct Reading {
    QDateTime time;
    int sensor = 0;
    double temperature = 20.580706299410057;
    double humidity = 46.7104590689921;
};

bool seedDatabase(const QString &path, const QList<Reading> &readings)
{
    const QString connection = "history-presentation-" + QUuid::createUuid().toString();
    bool ok = false;
    {
        auto db = QSqlDatabase::addDatabase("QSQLITE", connection);
        db.setDatabaseName(path);
        if (db.open()) {
            QSqlQuery query(db);
            ok = query.exec("CREATE TABLE sensor_history(sample_time TEXT,sensor_index INTEGER,"
                            "sensor_name TEXT,slave_id INTEGER,temperature REAL,humidity REAL)");
            ok = ok && query.prepare("INSERT INTO sensor_history VALUES(?,?,?,?,?,?)");
            for (const auto &reading : readings) {
                if (!ok)
                    break;
                query.bindValue(0, reading.time.toString(Qt::ISODateWithMs));
                query.bindValue(1, reading.sensor);
                query.bindValue(2, QString("温湿度模块%1").arg(reading.sensor + 1));
                query.bindValue(3, reading.sensor + 1);
                query.bindValue(4, reading.temperature);
                query.bindValue(5, reading.humidity);
                ok = query.exec();
            }
            if (!ok)
                qWarning() << query.lastError();
            db.close();
        } else {
            qWarning() << db.lastError();
        }
    }
    QSqlDatabase::removeDatabase(connection);
    return ok;
}

QDateTime sampleBase()
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    return QDateTime::fromMSecsSinceEpoch((now / 1000) * 1000 - 900000 + 123);
}

QPushButton *queryButton(HistoryDialog &dialog)
{
    for (auto *button : dialog.findChildren<QPushButton *>())
        if (button->text() == "查询")
            return button;
    return nullptr;
}

int gapCount(const QCPGraph *graph)
{
    int gaps = 0;
    for (auto it = graph->data()->constBegin(); it != graph->data()->constEnd(); ++it)
        if (std::isnan(it->value))
            ++gaps;
    return gaps;
}
}

class HistoryPresentationTests : public QObject
{
    Q_OBJECT
private slots:
    void sourceMigrationAndFiltering()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto path = dir.filePath("sources.db");
        const auto base = sampleBase();
        QVERIFY(seedDatabase(path, {{base}}));
        QVariantList rules;
        for (int i = 0; i < 4; ++i) {
            ZoneRule rule;
            rule.name = QString("zone-%1").arg(i);
            rule.monitored = false;
            rules.append(ZoneRuleCodec::encode(rule));
        }
        MonitorService service;
        QSignalSpy states(&service, &MonitorService::statusReady);
        service.initialize(path, rules);
        for (bool sim : {false, true}) {
            service.session(true, sim);
            service.sample(0, "test", 1, 25, 50, MonitorService::monotonicMs(),
                           base.addSecs(sim ? 2 : 1).toString(Qt::ISODateWithMs));
            QVERIFY(states.last()[3].toBool());
            service.lost(0);
            QCOMPARE(states.last()[2].toString(), QString("暂停监控"));
            QVERIFY(!states.last()[3].toBool());
            service.session(false, sim);
        }
        service.shutdown();
        HistoryDialog dialog(path);
        auto *table = dialog.findChild<QTableWidget *>("historyTable");
        auto *source = dialog.findChild<QComboBox *>("sourceCombo");
        auto *query = queryButton(dialog);
        QVERIFY(table && source && query);
        QTRY_VERIFY(query->isEnabled());
        QCOMPARE(table->rowCount(), 3);
        QCOMPARE(table->item(0, 5)->text(), QString("来源未知"));
        for (int i = 1; i <= 3; ++i) {
            source->setCurrentIndex(i);
            query->click();
            QTRY_VERIFY(query->isEnabled());
            QCOMPARE(table->rowCount(), 1);
            QCOMPARE(table->item(0, 5)->text(), source->currentText());
        }
    }

    void initTestCase()
    {
#ifdef Q_OS_WIN
        const int id = QFontDatabase::addApplicationFont("C:/Windows/Fonts/msyh.ttc");
        const auto names = QFontDatabase::applicationFontFamilies(id);
        if (!names.isEmpty())
            QApplication::setFont(QFont(names.first(), 10));
#endif
    }

    void gapsLabelsPrecisionAndLegend()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto base = sampleBase();
        QList<Reading> readings;
        for (qint64 offset : {0, 500, 1000, 600000, 600500, 601000})
            readings.append({base.addMSecs(offset)});
        QVERIFY(seedDatabase(directory.filePath("history.db"), readings));

        HistoryDialog dialog(directory.filePath("history.db"));
        dialog.resize(1100, 780);
        dialog.show();
        auto *table = dialog.findChild<QTableWidget *>();
        auto *plot = dialog.findChild<QCustomPlot *>();
        auto *query = queryButton(dialog);
        QVERIFY(table && plot && query);
        QTRY_VERIFY(query->isEnabled());
        QCOMPARE(table->rowCount(), 6);

        QCOMPARE(table->item(0, 0)->text(), base.toString("yyyy-MM-dd HH:mm:ss.zzz"));
        QVERIFY(table->item(0, 0)->text() != table->item(1, 0)->text());
        QCOMPARE(table->item(0, 3)->text(), QString("20.58"));
        QCOMPARE(table->item(0, 4)->text(), QString("46.71"));
        QCOMPARE(plot->graph(0)->data()->size(), 7);
        QCOMPARE(plot->graph(1)->data()->size(), 7);
        QCOMPARE(gapCount(plot->graph(0)), 1);
        QCOMPARE(gapCount(plot->graph(1)), 1);
        for (int i = 0; i < 4; ++i) {
            QCOMPARE(plot->graph(i * 2)->pen().widthF(), 2.0);
            QCOMPARE(plot->graph(i * 2 + 1)->pen().widthF(), 1.0);
            QCOMPARE(plot->graph(i * 2 + 1)->pen().style(), Qt::DashLine);
            QCOMPARE(plot->graph(i * 2)->scatterStyle().shape(), QCPScatterStyle::ssNone);
            QCOMPARE(plot->graph(i * 2 + 1)->scatterStyle().shape(), QCPScatterStyle::ssNone);
        }
        QVERIFY(plot->graph(8)->data()->isEmpty());
        QVERIFY(plot->graph(9)->data()->isEmpty());
        const auto first = plot->graph(0)->data()->constBegin();
        QCOMPARE(first->value, readings.first().temperature);
        QVERIFY(plot->xAxis->range().lower < first->key);
        QVERIFY(plot->yAxis->range().lower < readings.first().temperature);
        QVERIFY(plot->yAxis->range().upper > readings.first().humidity);
        const auto breakPoint = first + 3;
        QVERIFY(std::isnan(breakPoint->value));
        QVERIFY(breakPoint->key > base.addMSecs(1000).toMSecsSinceEpoch() / 1000.0);
        QVERIFY(breakPoint->key < base.addMSecs(600000).toMSecsSinceEpoch() / 1000.0);

        QCOMPARE(plot->legend->itemCount(), 2);
        QVERIFY(plot->legend->itemWithPlottable(plot->graph(0)));
        QVERIFY(plot->legend->itemWithPlottable(plot->graph(1)));
        QVERIFY(!plot->legend->itemWithPlottable(plot->graph(2)));
        QCOMPARE(plot->plotLayout()->element(1, 0), static_cast<QCPLayoutElement *>(plot->legend));
        QVERIFY(plot->legend->outerRect().top() >= plot->axisRect()->rect().bottom());

        const auto ticker = qSharedPointerDynamicCast<QCPAxisTickerDateTime>(plot->xAxis->ticker());
        QVERIFY(ticker);
        QVERIFY(ticker->timeZone().isValid());
        QVector<double> ticks, subTicks;
        QVector<QString> labels;
        ticker->generate(plot->xAxis->range(), QLocale(), 'g', 6, ticks, &subTicks, &labels);
        QVERIFY(!labels.isEmpty());
        QCOMPARE(ticks.size(), labels.size());
        for (qsizetype i = 0; i < labels.size(); ++i) {
            QVERIFY(!labels[i].isEmpty());
            const auto local = QDateTime::fromMSecsSinceEpoch(qint64(ticks[i] * 1000.0));
            QCOMPARE(labels[i], QLocale().toString(local, ticker->dateTimeFormat()));
        }
        QVERIFY(dialog.grab().save("history-presentation-fixed.png"));

        auto *sensor = dialog.findChild<QComboBox *>("sensorCombo");
        QVERIFY(sensor);
        sensor->setCurrentIndex(sensor->findData(1));
        QTest::mouseClick(query, Qt::LeftButton);
        QTRY_VERIFY(query->isEnabled());
        QCOMPARE(table->rowCount(), 0);
        QCOMPARE(plot->legend->itemCount(), 0);
        QVERIFY(!plot->legend->visible());
        QVERIFY(plot->axisRect()->rect().width() > plot->width() * 0.7);
        QVERIFY(dialog.grab().save("history-presentation-empty.png"));
        for (int i = 0; i < plot->graphCount(); ++i) {
            QVERIFY(plot->graph(i)->data()->isEmpty());
            QVERIFY(!plot->graph(i)->visible());
        }
        sensor->setCurrentIndex(sensor->findData(-1));
        QTest::mouseClick(query, Qt::LeftButton);
        QTRY_VERIFY(query->isEnabled());
        QCOMPARE(table->rowCount(), 6);
        QCOMPARE(plot->legend->itemCount(), 2);
        QVERIFY(plot->legend->visible());
        QCOMPARE(plot->plotLayout()->element(1, 0), static_cast<QCPLayoutElement *>(plot->legend));
        QVERIFY(plot->axisRect()->rect().width() > plot->width() * 0.7);
    }

    void slowCadenceAndMultipleModules()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto base = sampleBase();
        QList<Reading> readings;
        for (int i = 0; i < 5; ++i) {
            readings.append({base.addSecs(i * 60), 0, 25.0 + i, 50.0 + i});
            readings.append({base.addSecs(i * 60 + 1), 2, 15.0 + i, 70.0 + i});
        }
        QVERIFY(seedDatabase(directory.filePath("history.db"), readings));
        HistoryDialog dialog(directory.filePath("history.db"));
        dialog.show();
        auto *plot = dialog.findChild<QCustomPlot *>();
        auto *table = dialog.findChild<QTableWidget *>();
        auto *query = queryButton(dialog);
        QVERIFY(plot && table && query);
        QTRY_VERIFY(query->isEnabled());
        QCOMPARE(table->rowCount(), 10);
        QCOMPARE(plot->legend->itemCount(), 4);
        for (int i : {0, 1, 4, 5}) {
            QCOMPARE(plot->graph(i)->data()->size(), 5);
            QCOMPARE(gapCount(plot->graph(i)), 0);
            QVERIFY(plot->graph(i)->visible());
        }
        for (int i : {2, 3, 6, 7})
            QVERIFY(!plot->graph(i)->visible());
    }

    void sparseSamplesDoNotCreateAContinuousLine()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto base = sampleBase().addSecs(-600);
        QVERIFY(seedDatabase(directory.filePath("history.db"),
                             {{base, 0, 25.0, 50.0}, {base.addSecs(600), 0, 25.0, 50.0},
                              {base.addSecs(1200), 0, 26.0, 51.0},
                              {base.addMSecs(1200500), 0, 27.0, 52.0}}));
        HistoryDialog dialog(directory.filePath("history.db"));
        dialog.show();
        auto *plot = dialog.findChild<QCustomPlot *>();
        auto *query = queryButton(dialog);
        QVERIFY(plot && query);
        QTRY_VERIFY(query->isEnabled());
        QCOMPARE(plot->graph(0)->data()->size(), 6);
        QCOMPARE(gapCount(plot->graph(0)), 2);
        QCOMPARE(gapCount(plot->graph(1)), 2);
        QCOMPARE(plot->graph(0)->scatterStyle().shape(), QCPScatterStyle::ssNone);
        QCOMPARE(plot->graph(8)->lineStyle(), QCPGraph::lsNone);
        QVERIFY(plot->graph(8)->scatterStyle().shape() != QCPScatterStyle::ssNone);
        QCOMPARE(plot->graph(8)->data()->size(), 2);
        QCOMPARE(plot->graph(9)->data()->size(), 2);
        QCOMPARE(plot->graph(8)->data()->constBegin()->key, base.toMSecsSinceEpoch() / 1000.0);
        QCOMPARE((plot->graph(8)->data()->constEnd() - 1)->key, base.addSecs(600).toMSecsSinceEpoch() / 1000.0);
        QVERIFY(plot->graph(8)->visible());
        QVERIFY(!plot->legend->itemWithPlottable(plot->graph(8)));
        QCOMPARE(plot->legend->itemCount(), 2);
    }

    void timeLabelsRemainDistinctAndSeparated_data()
    {
        QTest::addColumn<double>("seconds");
        QTest::addColumn<int>("fontSize");
        QTest::addColumn<int>("windowWidth");
        QTest::newRow("subsecond") << 0.5 << 10 << 900;
        QTest::newRow("seconds-large-font") << 2.0 << 20 << 900;
        QTest::newRow("minutes-large-font") << 1200.0 << 20 << 900;
        QTest::newRow("days") << 7.0 * 86400 << 16 << 900;
        QTest::newRow("years") << 730.0 * 86400 << 20 << 900;
    }

    void timeLabelsRemainDistinctAndSeparated()
    {
        QFETCH(double, seconds);
        QFETCH(int, fontSize);
        QFETCH(int, windowWidth);
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        QVERIFY(seedDatabase(directory.filePath("history.db"), {}));
        HistoryDialog dialog(directory.filePath("history.db"));
        dialog.resize(windowWidth, 650);
        dialog.show();
        auto *plot = dialog.findChild<QCustomPlot *>();
        auto *query = queryButton(dialog);
        QVERIFY(plot && query);
        QTRY_VERIFY(query->isEnabled());
        QFont font = plot->xAxis->tickLabelFont();
        font.setPointSize(fontSize);
        plot->xAxis->setTickLabelFont(font);
        const auto base = sampleBase().toMSecsSinceEpoch() / 1000.0;
        plot->xAxis->setRange(base, base + seconds);

        for (int width : {windowWidth, windowWidth + 500, windowWidth}) {
            dialog.resize(width, 650);
            QApplication::processEvents();
            plot->replot();
            QVERIFY(plot->axisRect()->rect().width() > plot->width() * 0.7);
            const auto ticks = plot->xAxis->tickVector();
            const auto labels = plot->xAxis->tickVectorLabels();
            QVERIFY(labels.size() >= 2);
            QCOMPARE(ticks.size(), labels.size());
            const QFontMetricsF metrics(plot->xAxis->tickLabelFont());
            double previousRight = -std::numeric_limits<double>::infinity();
            for (qsizetype i = 0; i < labels.size(); ++i) {
                QVERIFY(!labels[i].isEmpty());
                if (i > 0)
                    QVERIFY(labels[i] != labels[i - 1]);
                double labelWidth = 0;
                for (const auto &line : labels[i].split('\n'))
                    labelWidth = qMax(labelWidth, metrics.horizontalAdvance(line));
                const auto center = plot->xAxis->coordToPixel(ticks[i]);
                QVERIFY2(center - labelWidth / 2 >= previousRight + 8,
                         qPrintable(QString("Labels overlap: %1, axis width %2")
                                        .arg(labels[i])
                                        .arg(plot->axisRect()->rect().width())));
                previousRight = center + labelWidth / 2;
            }
        }
        QVERIFY(dialog.grab().save(QString("history-time-axis-%1.png").arg(QTest::currentDataTag())));
    }
};

QTEST_MAIN(HistoryPresentationTests)
#include "test_historypresentation.moc"
