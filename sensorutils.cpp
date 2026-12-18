#include "sensorutils.h"

// 原始值转摄氏度
double SensorUtils::parseTemperature(quint16 rawValue)
{
    return rawValue >= 10000 ? -(rawValue - 10000) * 0.1 : rawValue * 0.1;
}
