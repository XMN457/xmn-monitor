// Nyamonitor uses the same sample types for live views and history recording.
#pragma once
#include <QtCore>
#include <memory>

QString sizeText(double bytes, bool rate = false);
QString percent(double n);
QString statusText(char state);
QString durationText(qint64 seconds);

struct Task {
    int pid = 0, ppid = 0, threads = 0, nice = 0;
    uint uid = UINT_MAX;
    QString name, user;
    char state = '?';
    quint64 start = 0, ticks = 0;
    qint64 rss = 0, read = -1, write = -1;
    double cpu = -1, input = -1, output = -1;
    auto id() const { return std::pair{pid, start}; }
    bool manageable() const;
};
using Identity = std::pair<int, quint64>;
struct Core {
    int id;
    double usage, mhz;
    int primary = -1; // First logical CPU in the kernel's sibling list.
    double temp = -1;
};
struct DiskCounters {
    qint64 read, write, busy, reads, writes, readMs, writeMs;
};
struct Disk {
    QString name, model;
    double size = -1, read = -1, write = -1, busy = -1;
    double readIops = -1, writeIops = -1, readLatency = -1, writeLatency = -1;
    qint64 readBytes = -1, writeBytes = -1, inFlight = -1;
    double temp = -1, sector = -1;
    QString type;
    qint64 mounted = 0, used = 0, available = 0;
    void setCounters(const DiskCounters &now, const DiskCounters *last, double seconds);
    double throughput() const { return read < 0 || write < 0 ? -1 : read + write; }
};
struct Graphics {
    QString id, name, kind, driver;
    double usage = -1, temp = -1, used = -1, total = -1, power = -1, mhz = -1;
    double minMhz = -1, maxMhz = -1, rc6 = -1;
    QHash<QByteArray, double> engines;
    int clients = -1;
    double memoryMhz = -1, memoryBusy = -1, free = -1, encoder = -1, decoder = -1;
    int pstate = -1, pcieGen = -1, pcieWidth = -1;
    bool estimated = false;
};
struct Sample {
    qint64 time = 0, uptime = 0, total = 0, available = 0, swap = 0, swapFree = 0;
    double cpu = -1, temp = -1, mhz = -1, maxMhz = -1, down = -1, up = -1;
    double cpuUser = -1, cpuSystem = -1, cpuWait = -1, baseMhz = -1;
    double load1 = -1, contextRate = -1, irqRate = -1;
    double cpuPower = -1;
    bool powerDenied = false;
    int threads = 0;
    QString cpuName, turbo, policy, adapters;
    QVector<Core> cores;
    QVector<Disk> disks;
    QVector<Graphics> gpus;
    QList<Task> tasks;
    double memory() const { return total ? 100.0 * (total - available) / total : -1; }
    QVector<Core> physicalCores() const;
    double metric(int index, const QString &id = {}) const;
};
class Collector {
    struct Impl;
    std::unique_ptr<Impl> d;

  public:
    Collector();
    ~Collector();
    Sample sample();
    void reset();
};
std::optional<Task> parseStat(const QByteArray &line);
std::optional<Task> taskByPid(int pid);
enum class Action { Terminate, Stop, Continue, Nice, Affinity };
QString act(const Task &task, Action action, int nice = 0, const QList<int> &cores = {});
QStringList openFiles(const Task &task);
