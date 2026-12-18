#ifndef SENSORUTILS_H
#define SENSORUTILS_H

#include <QtGlobal>

namespace SensorUtils {

double parseTemperature(quint16 rawValue);     // 原始寄存器值转摄氏度

}

#endif
