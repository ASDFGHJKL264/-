#ifndef SENSORUTILS_H
#define SENSORUTILS_H

#include <QtGlobal>

class QByteArray;

namespace SensorUtils {

quint16 modbusCrc16(const QByteArray &data);   // 算 Modbus CRC16
double parseTemperature(quint16 rawValue);     // 原始寄存器值转摄氏度
bool isOutsideThreshold(double value, double minimum, double maximum); // 是否超出上下限

}

#endif
