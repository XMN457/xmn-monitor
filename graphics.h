// Nyamonitor keeps GPU counters across samples to measure changes per device and engine.
#pragma once
#include "metrics.h"

// DRM counters are per client. Multiple file descriptors can refer to the same client.
class DrmEngines {
    using Clients = QHash<QByteArray, qint64>;
    QHash<QByteArray, QHash<QByteArray, Clients>> devices;

  public:
    void add(const QByteArray &fdinfo);
    double usage(const QByteArray &pci, const DrmEngines &last, qint64 elapsedNs,
                 Graphics *detail = nullptr) const;
};

class GraphicsCollector {
    QLibrary nvml{"libnvidia-ml.so.1"};
    bool active = false;
    QElapsedTimer discovery, clock;
    QStringList clients;
    DrmEngines previous;
    QHash<QString, double> lastRc6;
    template <typename... A> bool call(const char *symbol, A... args) {
        auto f = reinterpret_cast<int (*)(A...)>(nvml.resolve(symbol));
        return f && f(args...) == 0;
    }
    void nvidia(Graphics &g);
    void discover(const QList<Task> &tasks);

  public:
    ~GraphicsCollector();
    void reset();
    QVector<Graphics> sample(const QList<Task> &tasks);
};
