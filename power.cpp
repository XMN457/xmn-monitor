// Nyamonitor converts RAPL energy deltas or perf intervals into average CPU package watts.
#include "power.h"
#include "sensors.h"
#include <unistd.h>

PackageEnergy::PackageEnergy(const QString &root) {
    const QDir dir(root);
    QSet<QByteArray> packages;
    for (const auto &zone : dir.entryList({"*rapl*:*"}, QDir::Dirs)) {
        const auto path = dir.filePath(zone) + '/';
        const auto name = sensors::readFile(path + "name");
        // Core, DRAM, uncore and psys domains overlap with or extend beyond the package.
        if (!name.startsWith("package-") || packages.contains(name) || !QFile::exists(path + "energy_uj"))
            continue;
        packages.insert(name);
        zones.append({path + "energy_uj", sensors::readFile(path + "max_energy_range_uj").toLongLong()});
    }
}

double PackageEnergy::sample(double seconds, bool &denied) {
    denied = false;
    bool valid = !zones.isEmpty() && seconds > 0 && seconds < 30;
    double energy = 0;
    for (auto &zone : zones) {
        QFile file(zone.path);
        bool ok = false;
        qint64 now = -1;
        if (file.open(QIODevice::ReadOnly))
            now = file.readAll().trimmed().toLongLong(&ok);
        else if (access(QFile::encodeName(zone.path), R_OK) != 0 && (errno == EACCES || errno == EPERM))
            denied = true;
        const auto prev = std::exchange(zone.previous, ok ? now : -1);
        if (!ok || prev < 0 || now < 0)
            valid = false;
        else if (now >= prev)
            energy += now - prev;
        else if (zone.range >= prev && prev > zone.range * .9 && now < zone.range * .1)
            energy += zone.range - prev + now;
        else
            valid = false;
    }
    return valid ? energy / 1e6 / seconds : -1;
}

double PowerIntervals::parse(const QByteArray &line) {
    const auto fields = line.trimmed().split(';');
    if (fields.size() < 4 || fields[2].trimmed() != "Joules" || !fields[3].contains("energy-pkg"))
        return -1;
    bool ok;
    double elapsed = fields[0].toDouble(&ok);
    if (!ok || !std::isfinite(elapsed) || elapsed <= last)
        return -1;
    const double seconds = elapsed - std::exchange(last, elapsed);
    double joules = fields[1].toDouble(&ok);
    return ok && std::isfinite(joules) && joules >= 0 && seconds <= 5 ? joules / seconds : -1;
}

PowerSession::PowerSession() {
    connect(&process, &QProcess::readyReadStandardOutput, this, [this] {
        while (process.canReadLine()) {
            watts = intervals.parse(process.readLine());
            if (watts >= 0)
                fresh.start();
        }
    });
    connect(&process, &QProcess::finished, this, [this](int code) {
        fresh.invalidate();
        if (changed)
            changed(stopping ? "已停止功耗读取" : code == 126 ? "已取消授权" : "无法读取 CPU 封装能耗");
    });
    connect(&process, &QProcess::errorOccurred, this, [this](auto error) {
        if (error == QProcess::FailedToStart && changed)
            changed("无法启动系统授权工具");
    });
}
PowerSession::~PowerSession() {
    changed = {};
    if (running()) {
        stop();
        process.waitForFinished(1500);
    }
}
bool PowerSession::available() const {
    return QFileInfo("/usr/bin/pkexec").isExecutable() && QFileInfo("/usr/bin/perf").isExecutable() &&
           QFile::exists("/sys/bus/event_source/devices/power/events/energy-pkg");
}
double PowerSession::value() const {
    return running() && !stopping && fresh.isValid() && fresh.elapsed() < 3000 ? watts : -1;
}
void PowerSession::start() {
    if (running() || !available())
        return;
    stopping = false;
    intervals = {};
    fresh.invalidate();
    auto env = QProcessEnvironment::systemEnvironment();
    env.insert("LC_ALL", "C");
    process.setProcessEnvironment(env);
    process.setWorkingDirectory("/");
    // No shell, user parameters or files. cat blocks on our empty pipe; EOF ends the measurement.
    process.start("/usr/bin/pkexec",
                  {"--disable-internal-agent", "/usr/bin/perf", "stat", "-a", "-I", "1000", "--no-big-num",
                   "-x", ";", "--log-fd", "1", "-e", "power/energy-pkg/", "--", "/usr/bin/cat"});
}
void PowerSession::stop() {
    stopping = true;
    process.closeWriteChannel();
}
