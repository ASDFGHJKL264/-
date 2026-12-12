#pragma once
#include "monitorcore.h"
#include <QVariantMap>

// 规则在结构体、数据库 JSON 和界面消息之间转换。
namespace ZoneRuleCodec {
QVariantMap encode(const ZoneRule &rule); // 结构体转 Map
ZoneRule decode(const QVariantMap &map);  // Map 转结构体
}
