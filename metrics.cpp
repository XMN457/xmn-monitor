// Nyamonitor derives system and process rates from successive Linux counter snapshots.
#include "metrics.h"
#include "graphics.h"
#include "power.h"
#include "sensors.h"
#include <sys/pidfd.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/sysmacros.h>
#include <sched.h>
#include <signal.h>
#include <pwd.h>
#include <unistd.h>

using namespace sensors;
namespace {
const QString cpuRoot = "/sys/devices/system/cpu/";
const long ticksPerSecond = sysconf(_SC_CLK_TCK);
const long pageSize = sysconf(_SC_PAGESIZE);
QString userName(uint uid) {
    static thread_local QHash<uint, QString> users;
    if (!users.contains(uid)) {
        passwd pw, *entry = nullptr;
        char buf[16384];
        getpwuid_r(uid, &pw, buf, sizeof buf, &entry);
        users[uid] = entry ? QString::fromLocal8Bit(entry->pw_name) : QString::number(uid);
    }
    return users.value(uid);
}
struct Counters {
    qint64 a = 0, b = 0;
};
using Counts = QHash<QByteArray, Counters>;
double delta(qint64 cur, qint64 prev, double seconds) {
    return prev < 0 || cur < prev || seconds <= 0 ? -1 : (cur - prev) / seconds;
}
void rates(const Counts &cur, Counts &prev, double seconds, double &a, double &b) {
    bool valid = false;
    double x = 0, y = 0;
    for (auto it = cur.cbegin(); it != cur.cend(); ++it) {
        auto last = prev.constFind(it.key());
        if (last == prev.cend())
            continue;
        auto da = delta(it->a, last->a, seconds), db = delta(it->b, last->b, seconds);
        if (da < 0 || db < 0)
            continue;
        valid = true;
        x += da;
        y += db;
    }
    if (valid) {
        a = x;
        b = y;
    }
    prev = cur;
}

void mountedSpace(QVector<Disk> &disks) {
    // Match only direct block mounts; don't stat network mounts or double count bind mounts.
    QSet<QByteArray> counted;
    for (const auto &line : readFile("/proc/self/mountinfo").split('\n')) {
        const auto fields = line.split(' ');
        if (fields.size() < 6 || fields[2].startsWith("0:") || counted.contains(fields[2]))
            continue;
        const auto path = QFileInfo("/sys/dev/block/" + QString::fromLatin1(fields[2])).canonicalFilePath();
        if (path.isEmpty())
            continue;
        const auto name =
            QFile::exists(path + "/partition") ? path.section('/', -2, -2) : path.section('/', -1);
        auto disk = std::find_if(disks.begin(), disks.end(), [&](const Disk &d) { return d.name == name; });
        if (disk == disks.end())
            continue;
        auto mount = fields[4];
        mount.replace("\\040", " ").replace("\\011", "\t").replace("\\012", "\n").replace("\\134", "\\");
        struct stat st{};
        struct statvfs fs{};
        if (stat(mount.constData(), &st) ||
            QByteArray::number(major(st.st_dev)) + ':' + QByteArray::number(minor(st.st_dev)) != fields[2] ||
            statvfs(mount.constData(), &fs) || !fs.f_blocks || fs.f_bfree > fs.f_blocks)
            continue;
        counted.insert(fields[2]);
        disk->mounted += fs.f_blocks * fs.f_frsize;
        disk->used += (fs.f_blocks - fs.f_bfree) * fs.f_frsize;
        disk->available += fs.f_bavail * fs.f_frsize;
    }
}

double diskTemperature(const QString &base) {
    for (const auto &parent : {base + "device/", base + "device/hwmon/"})
        for (const auto &hw : QDir(parent).entryList({"hwmon[0-9]*"}, QDir::Dirs)) {
            auto temp = number(parent + hw + "/temp1_input", 1000);
            if (temp >= 0)
                return temp;
        }
    return -1;
}
} // namespace

void Disk::setCounters(const DiskCounters &now, const DiskCounters *last, double seconds) {
    readBytes = now.read;
    writeBytes = now.write;
    read = write = busy = readIops = writeIops = readLatency = writeLatency = -1;
    if (!last || seconds <= 0)
        return;
    read = delta(now.read, last->read, seconds);
    write = delta(now.write, last->write, seconds);
    readIops = delta(now.reads, last->reads, seconds);
    writeIops = delta(now.writes, last->writes, seconds);
    const double ms = delta(now.busy, last->busy, seconds);
    busy = ms < 0 ? -1 : qMin(100., ms / 10.);
    // No completed requests means unknown latency, even on an idle disk.
    if (readIops > 0)
        readLatency = delta(now.readMs, last->readMs, now.reads - last->reads);
    if (writeIops > 0)
        writeLatency = delta(now.writeMs, last->writeMs, now.writes - last->writes);
}

QString sizeText(double bytes, bool rate) {
    if (bytes < 0)
        return "—";
    static const QStringList units = {"B", "KiB", "MiB", "GiB", "TiB"};
    int i = 0;
    while (bytes >= 1024 && i < units.size() - 1) {
        ++i;
        bytes /= 1024;
    }
    return QString::number(bytes, 'f', i && bytes < 100 ? 1 : 0) + " " + units[i] + (rate ? "/s" : "");
}
QString percent(double n) {
    return n < 0 ? QString("—") : QString::number(n, 'f', 1) + "%";
}
QString statusText(char state) {
    switch (state) {
    case 'S':
        return "睡眠";
    case 'I':
        return "空闲";
    case 'D':
        return "等待 I/O";
    case 'R':
        return "运行中";
    case 'T':
    case 't':
        return "已暂停";
    case 'Z':
        return "僵尸";
    default:
        return QString(QChar::fromLatin1(state));
    }
}
QString durationText(qint64 n) {
    return (n >= 86400 ? QString::number(n / 86400) + " 天 " : QString()) +
           QTime(0, 0).addSecs(n % 86400).toString("HH:mm:ss");
}
QVector<Core> Sample::physicalCores() const {
    struct Group {
        double usage = 0, mhz = 0;
        double temp = -1;
        int loads = 0, frequencies = 0;
    };
    QMap<int, Group> groups;
    for (const auto &core : cores) {
        if (core.primary < 0)
            return {}; // No hardware topology available.
        auto &g = groups[core.primary];
        if (core.temp >= 0)
            g.temp = core.temp;
        if (core.usage >= 0) {
            g.usage += core.usage;
            ++g.loads;
        }
        if (core.mhz > 0) {
            g.mhz += core.mhz;
            ++g.frequencies;
        }
    }
    QVector<Core> result;
    for (const auto &[id, g] : groups.asKeyValueRange())
        result.append(
            {id, g.loads ? g.usage / g.loads : -1, g.frequencies ? g.mhz / g.frequencies : -1, id, g.temp});
    return result;
}
double Sample::metric(int i, const QString &id) const {
    switch (i) {
    case 0:
        return cpu;
    case 1:
        return memory();
    case 2: {
        double total = -1;
        for (const auto &d : disks) {
            if (d.name == id)
                return d.throughput();
            if (id.isEmpty() && d.throughput() >= 0)
                total = qMax(0., total) + d.throughput();
        }
        return total;
    }
    case 3:
        return down + up;
    case 4:
        for (const auto &g : gpus)
            if (g.id == id)
                return g.usage;
        break;
    }
    return -1;
}
std::optional<Task> parseStat(const QByteArray &line) {
    // comm may itself contain spaces and a right parenthesis.
    int left = line.indexOf('('), right = line.lastIndexOf(')');
    if (left < 1 || right <= left)
        return {};
    auto v = line.mid(right + 2).split(' ');
    if (v.size() < 22 || v[0].isEmpty())
        return {};
    Task p;
    p.pid = line.left(left).trimmed().toInt();
    p.name = QString::fromUtf8(line.mid(left + 1, right - left - 1)).simplified();
    p.state = v[0][0];
    p.ppid = v[1].toInt();
    p.ticks = v[11].toULongLong() + v[12].toULongLong();
    p.nice = v[16].toInt();
    p.threads = v[17].toInt();
    p.start = v[19].toULongLong();
    p.rss = v[21].toLongLong() * pageSize;
    if (p.pid <= 0)
        return {};
    return p;
}
std::optional<Task> taskByPid(int pid) {
    auto path = QString("/proc/%1").arg(pid);
    auto p = parseStat(readFile(path + "/stat"));
    if (!p || p->pid != pid)
        return {};
    p->uid = QFileInfo(path).ownerId();
    p->user = userName(p->uid);
    for (const auto &line : readFile(path + "/io").split('\n')) {
        if (line.startsWith("read_bytes:"))
            p->read = line.mid(11).trimmed().toLongLong();
        if (line.startsWith("write_bytes:"))
            p->write = line.mid(12).trimmed().toLongLong();
    }
    return p;
}

struct Collector::Impl {
    QElapsedTimer clock;
    Counts net, cpu;
    QHash<QByteArray, DiskCounters> disks;
    QHash<int, int> primary;
    QHash<QByteArray, QString> coreSensors;
    QHash<int, QString> corePaths;
    qint64 user = -1, system = -1, wait = -1, interrupts = -1, switches = -1;
    QHash<int, Task> previous;
    QString cpuName, temperature;
    GraphicsCollector graphics;
    PackageEnergy energy;
    Impl() {
        for (auto &line : readFile("/proc/cpuinfo").split('\n'))
            if (line.startsWith("model name")) {
                cpuName = QString::fromUtf8(line).section(':', 1).simplified();
                break;
            }
        for (auto &zone : QDir("/sys/class/thermal").entryList({"thermal_zone*"}, QDir::Dirs)) {
            auto p = "/sys/class/thermal/" + zone + "/";
            if (readFile(p + "type") == "x86_pkg_temp")
                temperature = p + "temp";
        }
        for (const auto &dev : QDir("/sys/class/hwmon").entryList({"hwmon*"}, QDir::Dirs)) {
            auto p = "/sys/class/hwmon/" + dev + "/";
            auto name = readFile(p + "name");
            if (temperature.isEmpty() && (name == "coretemp" || name == "k10temp"))
                temperature = p + "temp1_input";
            if (name != "coretemp")
                continue;
            const auto package = readFile(p + "temp1_label");
            if (!package.startsWith("Package id "))
                continue;
            for (const auto &file : QDir(p).entryList({"temp*_label"}, QDir::Files)) {
                auto label = readFile(p + file);
                if (label.startsWith("Core "))
                    coreSensors[package.mid(11) + ':' + label.mid(5)] = p + file.chopped(5) + "input";
            }
        }
    }
};
Collector::Collector() : d(std::make_unique<Impl>()) {}
Collector::~Collector() = default;
void Collector::reset() {
    d->clock.invalidate();
    d->cpu.clear();
    d->primary.clear();
    d->corePaths.clear();
    d->user = d->system = d->wait = d->interrupts = d->switches = -1;
    d->disks.clear();
    d->graphics.reset();
    d->previous.clear();
}
Sample Collector::sample() {
    Sample s;
    s.time = QDateTime::currentMSecsSinceEpoch();
    double dt = d->clock.isValid() ? d->clock.nsecsElapsed() / 1e9 : 0;
    d->clock.start();
    s.cpuPower = d->energy.sample(dt, s.powerDenied);
    s.cpuName = d->cpuName;
    s.uptime = readFile("/proc/uptime").split(' ').value(0).toDouble();
    bool hasLoad;
    const auto load = readFile("/proc/loadavg").split(' ').first().toDouble(&hasLoad);
    if (hasLoad)
        s.load1 = load;
    double mhz = 0;
    int count = 0;
    QHash<int, double> coreTemps;
    for (const auto &line : readFile("/proc/stat").split('\n')) {
        if (line.startsWith("intr ")) {
            auto interrupts = line.mid(5, line.indexOf(' ', 5) - 5).toLongLong();
            s.irqRate = delta(interrupts, std::exchange(d->interrupts, interrupts), dt);
        } else if (line.startsWith("ctxt ")) {
            auto switches = line.mid(5).toLongLong();
            s.contextRate = delta(switches, std::exchange(d->switches, switches), dt);
        }
        if (!line.startsWith("cpu"))
            continue;
        auto f = line.simplified().split(' ');
        if (f.size() < 9)
            continue;
        Counters now;
        for (int j = 1; j <= 8; ++j)
            now.a += f[j].toLongLong();
        now.b = f[4].toLongLong() + f[5].toLongLong();
        auto last = d->cpu.value(f[0]);
        d->cpu[f[0]] = now;
        double usage = last.a && now.a > last.a
                           ? std::clamp(100. - 100. * (now.b - last.b) / (now.a - last.a), 0., 100.)
                           : -1;
        if (f[0] == "cpu") {
            s.cpu = usage;
            auto share = [&](qint64 value, qint64 &previous) {
                const auto diff = delta(value, std::exchange(previous, value), now.a - last.a);
                return diff < 0 ? -1 : qMin(100., diff * 100.);
            };
            s.cpuUser = share(f[1].toLongLong() + f[2].toLongLong(), d->user);
            s.cpuSystem = share(f[3].toLongLong() + f[6].toLongLong() + f[7].toLongLong(), d->system);
            s.cpuWait = share(f[5].toLongLong(), d->wait);
        } else {
            int id = f[0].mid(3).toInt();
            const auto base = cpuRoot + QString("cpu%1/").arg(id);
            if (!d->primary.contains(id)) {
                auto siblings = readFile(base + "topology/core_cpus_list");
                if (siblings.isEmpty())
                    siblings = readFile(base + "topology/thread_siblings_list");
                bool ok;
                int first = siblings.split(',').first().split('-').first().toInt(&ok);
                d->primary[id] = ok ? first : -1;
                const auto key = readFile(base + "topology/physical_package_id") + ':' +
                                 readFile(base + "topology/core_id");
                if (d->coreSensors.contains(key))
                    d->corePaths[id] = d->coreSensors.value(key);
            }
            const auto primary = d->primary.value(id);
            const auto sensor = primary < 0 ? id : primary;
            if (d->corePaths.contains(id) && !coreTemps.contains(sensor))
                coreTemps[sensor] = number(d->corePaths.value(id), 1000);
            double freq = number(base + "cpufreq/scaling_cur_freq", 1000);
            s.cores.append({id, usage, freq, primary, coreTemps.value(sensor, -1)});
            if (freq > 0) {
                mhz += freq;
                ++count;
            }
        }
    }
    if (count)
        s.mhz = mhz / count;
    s.maxMhz = number(cpuRoot + "cpu0/cpufreq/scaling_max_freq", 1000);
    s.baseMhz = number(cpuRoot + "cpu0/cpufreq/base_frequency", 1000);
    if (!d->temperature.isEmpty())
        s.temp = number(d->temperature, 1000);
    auto turbo = readFile(cpuRoot + "intel_pstate/no_turbo");
    s.turbo = turbo == "0" ? "已允许" : turbo == "1" ? "已关闭" : "—";
    s.policy = QString::fromUtf8(readFile(cpuRoot + "cpu0/cpufreq/energy_performance_preference"));
    if (s.policy.isEmpty())
        s.policy = QString::fromUtf8(readFile(cpuRoot + "cpu0/cpufreq/scaling_governor"));
    for (const auto &line : readFile("/proc/meminfo").split('\n')) {
        const auto f = line.simplified().split(' ');
        if (f.size() < 2)
            continue;
        auto n = f[1].toLongLong() * 1024;
        if (f[0] == "MemTotal:")
            s.total = n;
        if (f[0] == "MemAvailable:")
            s.available = n;
        if (f[0] == "SwapTotal:")
            s.swap = n;
        if (f[0] == "SwapFree:")
            s.swapFree = n;
    }
    QHash<QByteArray, DiskCounters> disks;
    for (const auto &line : readFile("/proc/diskstats").split('\n')) {
        auto f = line.simplified().split(' ');
        if (f.size() < 13)
            continue;
        Disk disk;
        disk.name = QString::fromUtf8(f[2]);
        const auto base = "/sys/block/" + disk.name + "/";
        if (!QFile::exists(base + "device") || disk.name.startsWith("sr"))
            continue;
        disk.model = QString::fromUtf8(readFile(base + "device/model")).simplified();
        disk.size = number(base + "size") * 512;
        disk.sector = number(base + "queue/physical_block_size");
        disk.temp = diskTemperature(base);
        disk.inFlight = f[11].toLongLong();
        const auto rotational = readFile(base + "queue/rotational");
        if (disk.name.startsWith("nvme"))
            disk.type = "NVMe";
        else if (rotational == "1")
            disk.type = "HDD";
        else if (rotational == "0")
            disk.type = "SSD";
        // diskseq changes when a new disk reuses the same block device name.
        const auto key = f[2] + ':' + readFile(base + "diskseq");
        DiskCounters now{f[5].toLongLong() * 512, f[9].toLongLong() * 512, f[12].toLongLong(),
                         f[3].toLongLong(),       f[7].toLongLong(),       f[6].toLongLong(),
                         f[10].toLongLong()};
        auto last = d->disks.constFind(key);
        disk.setCounters(now, last == d->disks.cend() ? nullptr : &last.value(), dt);
        disks.insert(key, now);
        s.disks.append(disk);
    }
    d->disks = std::move(disks);
    mountedSpace(s.disks);
    Counts net;
    QStringList adapters;
    for (const auto &line : readFile("/proc/net/dev").split('\n')) {
        int sep = line.indexOf(':');
        if (sep < 0)
            continue;
        auto name = line.left(sep).trimmed();
        auto f = line.mid(sep + 1).simplified().split(' ');
        if (name == "lo" || f.size() < 9)
            continue;
        net[name] = {f[0].toLongLong(), f[8].toLongLong()};
        adapters << QString::fromUtf8(name);
    }
    s.adapters = adapters.join("  ·  ");
    rates(net, d->net, dt, s.down, s.up);
    QHash<int, Task> next;
    for (const auto &name : QDir("/proc").entryList({"[0-9]*"}, QDir::Dirs, QDir::Unsorted)) {
        auto p = taskByPid(name.toInt());
        if (!p)
            continue;
        auto prev = d->previous.constFind(p->pid);
        if (prev != d->previous.cend() && prev->start == p->start && dt > 0 && !s.cores.empty()) {
            p->cpu = std::clamp(100. * delta(p->ticks, prev->ticks, dt) / ticksPerSecond / s.cores.size(), 0.,
                                100.);
            p->input = delta(p->read, prev->read, dt);
            p->output = delta(p->write, prev->write, dt);
        }
        s.threads += p->threads;
        s.tasks << *p;
        next[p->pid] = *p;
    }
    d->previous = std::move(next);
    s.gpus = d->graphics.sample(s.tasks);
    return s;
}

bool Task::manageable() const {
    static const QStringList protectedNames = {"systemd",  "kwin_wayland", "kwin_x11",    "plasmashell",
                                               "Xwayland", "dbus-broker",  "dbus-daemon", "gnome-shell"};
    return pid > 1 && pid != getpid() && start && uid == getuid() && uid != 0 && state != 'Z' &&
           !protectedNames.contains(name);
}

QString act(const Task &p, Action action, int nice, const QList<int> &cores) {
    if (!p.manageable())
        return "仅允许管理本用户的普通进程";
    int fd = pidfd_open(p.pid, 0);
    if (fd < 0)
        return QString::fromLocal8Bit(strerror(errno));
    auto guard = qScopeGuard([fd] { close(fd); });
    auto live = taskByPid(p.pid);
    if (!live || live->id() != p.id() || !live->manageable() || live->name != p.name)
        return "进程已退出或身份已改变";
    int rc;
    if (action == Action::Nice) {
        if (nice < live->nice || nice > 19)
            return "只支持降低调度优先级";
        rc = setpriority(PRIO_PROCESS, p.pid, nice);
    } else if (action == Action::Affinity) {
        if (cores.isEmpty())
            return "至少保留一个逻辑 CPU";
        cpu_set_t set;
        CPU_ZERO(&set);
        for (int n : cores) {
            if (n < 0 || n >= CPU_SETSIZE)
                return "CPU 编号超出范围";
            CPU_SET(n, &set);
        }
        rc = sched_setaffinity(p.pid, sizeof(set), &set);
    } else {
        int sig = action == Action::Stop ? SIGSTOP : action == Action::Continue ? SIGCONT : SIGTERM;
        rc = pidfd_send_signal(fd, sig, nullptr, 0);
    }
    return rc == 0 ? QString() : QString::fromLocal8Bit(strerror(errno));
}

QStringList openFiles(const Task &p) {
    if (p.uid != getuid())
        return {};
    QStringList out;
    QDir fds(QString("/proc/%1/fd").arg(p.pid));
    for (const auto &name :
         fds.entryList(QDir::AllEntries | QDir::System | QDir::NoDotAndDotDot, QDir::Unsorted)) {
        auto target = QFileInfo(fds.filePath(name)).readSymLink();
        if (target.startsWith('/'))
            out << target;
    }
    auto live = taskByPid(p.pid);
    if (!live || live->uid != p.uid || live->id() != p.id())
        return {};
    out.removeDuplicates();
    out.sort();
    return out;
}
