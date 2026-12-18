#ifndef HISTORYDIALOG_H
#define HISTORYDIALOG_H

#include "qcustomplot.h"
#include <QDialog>
#include <QVariantList>
class HistoryQuery;
class QPushButton;
class QLabel;

class QComboBox;
class QDateTimeEdit;
class QTableWidget;

class HistoryDialog final : public QDialog
{
    Q_OBJECT
public:
    HistoryDialog(const QString &databasePath, QWidget *parent = nullptr); // 建查询界面

private:
    void setQueryEnabled(bool enabled);
    void queryData();          // 发起一次查询
    HistoryQuery *m_query;     // 后台查询器
    QPushButton *m_queryButton, *m_previous, *m_next; // 查询、上一页、下一页
    QLabel *m_pageLabel;       // 页码
    int m_offset = 0, m_requestedSensor = -1; // 当前偏移、请求的模块
    void showRows(const QVariantList &rows);  // 填表和画曲线
    QDateTimeEdit *m_startEdit; // 开始时间
    QDateTimeEdit *m_endEdit;   // 结束时间
    QComboBox *m_sourceCombo;   // 来源筛选
    QComboBox *m_sensorCombo;   // 模块筛选
    QTableWidget *m_table;      // 记录表
    QCustomPlot *m_plot;        // 历史曲线
};

#endif
