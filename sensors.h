// Nyamonitor reads kernel sensor files here; missing or invalid numeric readings return -1.
#pragma once
#include <QFile>

namespace sensors {
inline QByteArray readFile(const QString &path) {
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll().trimmed() : QByteArray{};
}
inline double number(const QString &path, double scale = 1) {
    bool ok;
    double v = readFile(path).toDouble(&ok);
    return ok ? v / scale : -1;
}
} // namespace sensors
