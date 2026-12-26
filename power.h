// Nyamonitor separates direct powercap reads from the optional authorized perf session.
#pragma once
#include <QtCore>

class PackageEnergy {
    struct Zone {
        QString path;
        qint64 range, previous = -1;
    };
    QList<Zone> zones;

  public:
    explicit PackageEnergy(const QString &root = "/sys/class/powercap");
    double sample(double seconds, bool &denied);
};

// perf stat prints elapsed time and energy consumed during each interval.
class PowerIntervals {
    double last = 0;

  public:
    double parse(const QByteArray &line);
};

class PowerSession : public QObject {
    QProcess process;
    PowerIntervals intervals;
    QElapsedTimer fresh;
    double watts = -1;
    bool stopping = false;

  public:
    PowerSession();
    ~PowerSession();
    std::function<void(const QString &)> changed;
    bool available() const;
    bool running() const { return process.state() != QProcess::NotRunning; }
    double value() const;
    void start();
    void stop();
};
