#pragma once
#include <QVariantMap>
#include <QString>

namespace TaskReport {
// 把任务快照和区域统计拼成 CSV，不查库。
QString toCsv(const QVariantMap &task, const QVariantList &zones);
}
