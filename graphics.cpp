// Nyamonitor samples each GPU using driver counters, NVML or per-client DRM engine times.
#include "graphics.h"
#include "sensors.h"
#include <dirent.h>
#include <unistd.h>

using namespace sensors;

void DrmEngines::add(const QByteArray &fdinfo) {
    QByteArray pci, client;
    const auto lines = fdinfo.split('\n');
    for (const auto &line : lines) {
        if (line.startsWith("drm-pdev:"))
            pci = line.sliced(9).trimmed();
        if (line.startsWith("drm-client-id:"))
            client = line.sliced(14).trimmed();
    }
    if (pci.isEmpty() || client.isEmpty())
        return;
    for (const auto &line : lines) {
        if (!line.startsWith("drm-engine-") || !line.endsWith(" ns"))
            continue;
        auto sep = line.indexOf(':');
        if (sep <= 11)
            continue;
        bool ok;
        auto ns = line.mid(sep + 1).chopped(3).trimmed().toLongLong(&ok);
        if (ok && ns >= 0)
            devices[pci][line.mid(11, sep - 11)][client] = ns;
    }
}

double DrmEngines::usage(const QByteArray &pci, const DrmEngines &last, qint64 elapsedNs,
                         Graphics *detail) const {
    if (elapsedNs <= 0 || !devices.contains(pci) || !last.devices.contains(pci))
        return -1;
    double peak = -1;
    QSet<QByteArray> clientIds;
    // Engines run concurrently. Report the busiest engine class, without adding overlapping loads.
    const auto &engines = devices[pci];
    for (const auto &[engine, clients] : engines.asKeyValueRange()) {
        const auto prev = last.devices[pci].value(engine);
        double busy = 0;
        bool valid = false;
        for (const auto &[client, now] : clients.asKeyValueRange()) {
            clientIds.insert(client);
            auto before = prev.value(client, -1);
            if (before < 0 || now < before)
                continue;
            busy += now - before;
            valid = true;
        }
        if (valid) {
            auto load = qMin(100., busy * 100. / elapsedNs);
            peak = qMax(peak, load);
            if (detail)
                detail->engines.insert(engine, load);
        }
    }
    if (detail)
        detail->clients = clientIds.size();
    return peak;
}

void GraphicsCollector::discover(const QList<Task> &tasks) {
    clients.clear();
    for (const auto &task : tasks) {
        if (task.uid != getuid())
            continue;
        const auto base = QString("/proc/%1/").arg(task.pid);
        DIR *dir = opendir(QFile::encodeName(base + "fd"));
        if (!dir)
            continue;
        while (auto entry = readdir(dir)) {
            char prefix[9];
            if (readlinkat(dirfd(dir), entry->d_name, prefix, sizeof prefix) == sizeof prefix &&
                memcmp(prefix, "/dev/dri/", sizeof prefix) == 0)
                clients.append(base + "fdinfo/" + QString::fromLatin1(entry->d_name));
        }
        closedir(dir);
    }
    discovery.start();
}

GraphicsCollector::~GraphicsCollector() {
    if (active)
        call("nvmlShutdown");
}
void GraphicsCollector::reset() {
    previous = {};
    lastRc6.clear();
    discovery.invalidate();
    clock.invalidate();
}

void GraphicsCollector::nvidia(Graphics &g) {
    // Match by PCI address: NVML and DRM do not share a numbering scheme.
    if (!active)
        active = QFile::exists("/dev/nvidiactl") && nvml.load() && call("nvmlInit_v2");
    void *device = nullptr;
    if (!active || !call("nvmlDeviceGetHandleByPciBusId_v2", g.id.toLatin1().constData(), &device))
        return;
    struct {
        unsigned gpu, mem;
    } util{};
    struct {
        unsigned long long total, free, used;
    } mem{};
    char name[128]{};
    unsigned n = 0;
    if (call("nvmlDeviceGetName", device, name, 128u))
        g.name = QString::fromUtf8(name);
    if (call("nvmlDeviceGetUtilizationRates", device, &util)) {
        g.usage = util.gpu;
        g.memoryBusy = util.mem;
    }
    if (call("nvmlDeviceGetClockInfo", device, 0u, &n))
        g.mhz = n;
    if (call("nvmlDeviceGetClockInfo", device, 2u, &n))
        g.memoryMhz = n;
    if (call("nvmlDeviceGetPerformanceState", device, &n) && n <= 15)
        g.pstate = n;
    if (call("nvmlDeviceGetCurrPcieLinkGeneration", device, &n))
        g.pcieGen = n;
    if (call("nvmlDeviceGetCurrPcieLinkWidth", device, &n))
        g.pcieWidth = n;
    unsigned period = 0;
    if (call("nvmlDeviceGetEncoderUtilization", device, &n, &period))
        g.encoder = n;
    if (call("nvmlDeviceGetDecoderUtilization", device, &n, &period))
        g.decoder = n;
    if (call("nvmlDeviceGetTemperature", device, 0u, &n))
        g.temp = n;
    if (call("nvmlDeviceGetPowerUsage", device, &n))
        g.power = n / 1000.;
    if (call("nvmlDeviceGetMemoryInfo", device, &mem)) {
        g.total = mem.total;
        g.used = mem.used;
        g.free = mem.free;
    }
}

QVector<Graphics> GraphicsCollector::sample(const QList<Task> &tasks) {
    QMap<QString, QString> cards;
    const QDir drm("/sys/class/drm");
    for (const auto &card : drm.entryList({"card[0-9]*"}, QDir::Dirs)) {
        if (card.contains('-')) // Output connector, e.g. card1-eDP-1.
            continue;
        auto path = drm.filePath(card) + '/';
        auto id = QFileInfo(path + "device").canonicalFilePath().section('/', -1);
        if (!id.isEmpty())
            cards[id] = path;
    }
    // NVIDIA can be available through NVML even when nvidia_drm is not loaded.
    for (const auto &id : QDir("/proc/driver/nvidia/gpus").entryList(QDir::Dirs | QDir::NoDotAndDotDot))
        if (!cards.contains(id))
            cards.insert(id, {});

    QVector<Graphics> result;
    bool needEngines = false;
    const auto elapsed = clock.isValid() ? clock.nsecsElapsed() : 0;
    clock.start();
    QHash<QString, double> rc6;
    for (const auto &[id, path] : cards.asKeyValueRange()) {
        const auto dir = path.isEmpty() ? "/sys/bus/pci/devices/" + id + '/' : path + "device/";
        const auto vendor = readFile(dir + "vendor");
        Graphics g;
        g.id = id;
        g.driver = QFileInfo(dir + "driver").canonicalFilePath().section('/', -1);
        for (const auto &line : readFile("/run/udev/data/+pci:" + id).split('\n'))
            if (line.startsWith("E:ID_MODEL_FROM_DATABASE="))
                g.name = QString::fromUtf8(line).section('=', 1);
        g.kind = "GPU";
        if (vendor == "0x8086") {
            g.kind = id.endsWith(":00:02.0") ? "核显" : "独显";
            if (g.name.contains('['))
                g.name = g.name.section('[', -1).section(']', 0, 0);
            g.name = "Intel " + (g.name.isEmpty() ? g.driver : g.name);
            g.mhz = number(path + "gt_cur_freq_mhz");
            g.minMhz = number(path + "gt_min_freq_mhz");
            g.maxMhz = number(path + "gt_max_freq_mhz");
            if (number(path + "power/rc6_enable") > 0) {
                const double ms = number(path + "power/rc6_residency_ms");
                const double last = lastRc6.value(id, -1);
                rc6.insert(id, ms);
                if (elapsed > 0 && last >= 0 && ms >= last)
                    g.rc6 = qMin(100., (ms - last) * 1e8 / elapsed);
            }
        } else if (vendor == "0x10de" || path.isEmpty()) {
            g.kind = "独显";
            nvidia(g);
        } else if (vendor == "0x1002") {
            if (g.name.contains("Radeon RX"))
                g.kind = "独显";
            else if (g.name.contains("Graphics") || g.name.contains("APU"))
                g.kind = "核显";
        }
        if (g.name.isEmpty())
            g.name = g.driver + "  " + id;
        if (g.usage < 0)
            g.usage = number(dir + "gpu_busy_percent");
        if (g.total < 0) {
            g.total = number(dir + "mem_info_vram_total");
            g.used = number(dir + "mem_info_vram_used");
        }
        g.estimated = g.usage < 0 && (g.driver == "i915" || g.driver == "xe" || g.driver == "amdgpu");
        needEngines |= g.estimated;
        result.append(g);
    }
    lastRc6 = std::move(rc6);
    if (needEngines) {
        // Only rescan file descriptors periodically. Read known GPU clients at the normal sample rate.
        if (!discovery.isValid() || discovery.elapsed() >= 3000)
            discover(tasks);
        DrmEngines current;
        for (const auto &file : std::as_const(clients))
            current.add(readFile(file));
        for (auto &g : result)
            if (g.estimated)
                g.usage = current.usage(g.id.toLatin1(), previous, elapsed, &g);
        previous = std::move(current);
    } else {
        previous = {};
        discovery.invalidate();
    }
    return result;
}
