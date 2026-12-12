#pragma once

#include <QStringList>

namespace SerialPortPolicy {
// 优先保留用户当前选择，其次是配置里的端口。
inline QString preferred(const QStringList &available, const QString &current,
                         const QString &configured, bool simulator)
{
    if (simulator)
        return QStringLiteral("SIMULATOR");
    if (available.contains(current))
        return current;
    if (available.contains(configured))
        return configured;
    return available.isEmpty() ? QString() : available.first();
}

// 保存时只写真实存在且非空的端口，否则沿用原值。
inline QString savedPort(const QStringList &available, const QString &selected,
                         const QString &previous, bool simulator)
{
    return !simulator && !selected.isEmpty() && available.contains(selected)
               ? selected : previous;
}
}
