#include "window.h"
#include "graphics.h"
#include "packages.h"
#include "terminal.h"
#include <QTest>
#include <csignal>
#include <sched.h>
#include <unistd.h>

#define CHECK(x)                                                                                             \
    do {                                                                                                     \
        if (!(x)) {                                                                                          \
            qCritical() << "FAIL" << __LINE__ << #x;                                                         \
            return 1;                                                                                        \
        }                                                                                                    \
    } while (false)

static bool writeFile(const QString &path, const QByteArray &data) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(data) == data.size();
}
static QByteArray fileData(const QString &path) {
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}
static QByteArray desktopFile(const QString &name, bool hidden, const QString &scope = {},
                              const QString &zh = {}) {
    QByteArray data = "[Desktop Entry]\nType=Application\nName=" + name.toUtf8() + "\n";
    if (!zh.isEmpty())
        data += "Name[zh_CN]=" + zh.toUtf8() + "\n";
    data += QByteArray("Hidden=") + (hidden ? "true" : "false") + "\n";
    if (!scope.isEmpty())
        data += "OnlyShowIn=" + scope.toUtf8() + "\n";
    data += "Exec=true\n[Desktop Action test]\nName=Test\nHidden=false\n";
    return data;
}
static int startupRow(const Records &r, const QString &file) {
    for (int i = 0; i < r.rows.size(); ++i)
        if (r.rows.at(i).value(2) == file)
            return i;
    return -1;
}

static int startups(const QString &root) {
    const auto personal = root + "/startups-personal/autostart";
    const auto sysA = root + "/startups-sys-a/autostart";
    const auto sysB = root + "/startups-sys-b/autostart";
    const QStringList systemDirs{sysA, sysB};
    CHECK(QDir().mkpath(personal) && QDir().mkpath(sysA) && QDir().mkpath(sysB));

    const auto oldConfigDirs = qgetenv("XDG_CONFIG_DIRS");
    qputenv("XDG_CONFIG_DIRS", (root + "/cfg-a:" + root + "/cfg-b:" + root + "/cfg-a").toUtf8());
    CHECK(systemStartupDirectories() == QStringList({root + "/cfg-a/autostart", root + "/cfg-b/autostart"}));
    qputenv("XDG_CONFIG_DIRS", QByteArray());
    CHECK(systemStartupDirectories() == QStringList{"/etc/xdg/autostart"});
    qputenv("XDG_CONFIG_DIRS", "relative/config");
    CHECK(systemStartupDirectories() == QStringList{"/etc/xdg/autostart"});
    qputenv("XDG_CONFIG_DIRS", oldConfigDirs);

    CHECK(writeFile(personal + "/one.desktop", desktopFile("One", true, "KDE;", "个人一")));
    CHECK(writeFile(personal + "/two.desktop", desktopFile("Two", false)));
    const auto outside = root + "/startups-personal/outside.desktop";
    CHECK(writeFile(outside, desktopFile("Outside", false)));
    CHECK(QFile::link(outside, personal + "/link.desktop"));
    CHECK(writeFile(personal + "/notes.txt", "[Desktop Entry]\nName=Notes\n"));
    CHECK(writeFile(personal + "/empty.desktop", "[Desktop Entry]\nType=Application\nExec=true\n"));
    CHECK(QDir().mkpath(personal + "/folder.desktop"));

    auto list = startupEntries(personal);
    CHECK(list.headers.size() == 5 && list.headers.value(4) == "文件位置");
    CHECK(list.rows.size() == 2);
    int one = startupRow(list, "one.desktop"), two = startupRow(list, "two.desktop");
    CHECK(one >= 0 && two >= 0);
    CHECK(list.rows[one][0] == "个人一" && list.rows[one][1] == "已禁用" && list.rows[one][3] == "KDE;" &&
          list.rows[one][4] == personal + "/one.desktop");
    CHECK(list.rows[two][0] == "Two" && list.rows[two][1] == "已启用" && list.rows[two][3] == "全部" &&
          list.rows[two][4] == personal + "/two.desktop");

    CHECK(setStartup(personal, "one.desktop", true).isEmpty());
    CHECK(fileData(personal + "/one.desktop").contains("[Desktop Entry]\nHidden=false\n") &&
          fileData(personal + "/one.desktop").contains("[Desktop Action test]\nName=Test\nHidden=false\n"));
    CHECK(startupEntries(personal).rows[startupRow(startupEntries(personal), "one.desktop")][1] == "已启用");
    CHECK(setStartup(personal, "one.desktop", false).isEmpty());
    CHECK(startupEntries(personal).rows[startupRow(startupEntries(personal), "one.desktop")][1] == "已禁用");
    const auto outsideBefore = fileData(outside);
    CHECK(!setStartup(personal, "link.desktop", true).isEmpty());
    CHECK(!setStartup(personal, "../outside.desktop", true).isEmpty());
    CHECK(!setStartup(personal, "notes.txt", true).isEmpty());
    CHECK(!setStartup(personal, "missing.desktop", true).isEmpty());
    CHECK(fileData(outside) == outsideBefore);

    CHECK(!removeStartup(personal, "link.desktop").isEmpty());
    CHECK(QFileInfo(personal + "/link.desktop").isSymLink() && QFileInfo::exists(outside));
    CHECK(!removeStartup(personal, "../outside.desktop").isEmpty());
    CHECK(!removeStartup(personal, outside).isEmpty());
    CHECK(QFileInfo::exists(outside));
    CHECK(!removeStartup(personal, "folder.desktop").isEmpty());
    CHECK(QFileInfo(personal + "/folder.desktop").isDir());
    CHECK(!removeStartup(personal, "notes.txt").isEmpty());
    CHECK(QFileInfo::exists(personal + "/notes.txt"));
    CHECK(!removeStartup(personal, "missing.desktop").isEmpty());
    CHECK(!removeStartup(personal, "").isEmpty());

    CHECK(removeStartup(personal, "one.desktop").isEmpty());
    CHECK(removeStartup(personal, "two.desktop").isEmpty());
    CHECK(!QFileInfo::exists(personal + "/one.desktop") && !QFileInfo::exists(personal + "/two.desktop"));
    CHECK(startupEntries(personal).rows.isEmpty());
    CHECK(QFile::remove(personal + "/empty.desktop"));

    const auto alphaData = desktopFile("Alpha", true, "KDE;");
    const auto betaData = desktopFile("Beta", false);
    const auto gammaData = desktopFile("Gamma", false, {}, "伽马");
    const auto deltaData = desktopFile("Delta", false);
    CHECK(writeFile(sysA + "/alpha.desktop", alphaData));
    CHECK(writeFile(sysA + "/beta.desktop", betaData));
    CHECK(writeFile(sysB + "/alpha.desktop", desktopFile("Alpha Duplicate", false)));
    CHECK(writeFile(sysB + "/gamma.desktop", gammaData));
    CHECK(writeFile(sysB + "/delta.desktop", deltaData));
    CHECK(QFile::link(outside, sysA + "/syslink.desktop"));
    auto sysList = systemStartupEntries(personal, systemDirs);
    CHECK(sysList.rows.size() == 4);
    int alpha = startupRow(sysList, "alpha.desktop"), beta = startupRow(sysList, "beta.desktop");
    int gamma = startupRow(sysList, "gamma.desktop"), delta = startupRow(sysList, "delta.desktop");
    CHECK(alpha >= 0 && beta >= 0 && gamma >= 0 && delta >= 0);
    CHECK(sysList.rows[alpha][0] == "Alpha" && sysList.rows[alpha][1] == "已禁用（系统）" &&
          sysList.rows[alpha][3] == "KDE;" && sysList.rows[alpha][4] == sysA + "/alpha.desktop");
    CHECK(sysList.rows[beta][0] == "Beta" && sysList.rows[beta][1] == "已启用");
    CHECK(sysList.rows[gamma][0] == "伽马" && sysList.rows[gamma][1] == "已启用" &&
          sysList.rows[gamma][4] == sysB + "/gamma.desktop");
    CHECK(sysList.rows[delta][0] == "Delta" && sysList.rows[delta][1] == "已启用");

    CHECK(writeFile(personal + "/beta.desktop", desktopFile("Beta", true)));
    sysList = systemStartupEntries(personal, systemDirs);
    beta = startupRow(sysList, "beta.desktop");
    CHECK(sysList.rows[beta][1] == "已禁用（个人覆盖）");
    list = startupEntries(personal);
    CHECK(list.rows.size() == 1 && list.rows[0][0] == "Beta" && list.rows[0][1] == "已禁用");
    CHECK(setSystemStartup(personal, "beta.desktop", true, systemDirs).isEmpty());
    CHECK(fileData(sysA + "/beta.desktop") == betaData &&
          fileData(personal + "/beta.desktop").contains("Hidden=false"));
    sysList = systemStartupEntries(personal, systemDirs);
    CHECK(sysList.rows[startupRow(sysList, "beta.desktop")][1] == "已启用（个人覆盖）");
    CHECK(setSystemStartup(personal, "beta.desktop", false, systemDirs).isEmpty());
    CHECK(fileData(sysA + "/beta.desktop") == betaData &&
          fileData(personal + "/beta.desktop").contains("Hidden=true"));
    sysList = systemStartupEntries(personal, systemDirs);
    CHECK(sysList.rows[startupRow(sysList, "beta.desktop")][1] == "已禁用（个人覆盖）");

    CHECK(setSystemStartup(personal, "alpha.desktop", true, systemDirs).isEmpty());
    CHECK(fileData(sysA + "/alpha.desktop") == alphaData);
    CHECK(fileData(personal + "/alpha.desktop").contains("Hidden=false"));
    sysList = systemStartupEntries(personal, systemDirs);
    CHECK(sysList.rows[startupRow(sysList, "alpha.desktop")][1] == "已启用（个人覆盖）");
    list = startupEntries(personal);
    CHECK(list.rows.size() == 2 && list.rows[startupRow(list, "alpha.desktop")][1] == "已启用");
    CHECK(setSystemStartup(personal, "alpha.desktop", false, systemDirs).isEmpty());
    CHECK(fileData(sysA + "/alpha.desktop") == alphaData);
    sysList = systemStartupEntries(personal, systemDirs);
    CHECK(sysList.rows[startupRow(sysList, "alpha.desktop")][1] == "已禁用（个人覆盖）");

    CHECK(setSystemStartup(personal, "gamma.desktop", false, systemDirs).isEmpty());
    CHECK(fileData(sysB + "/gamma.desktop") == gammaData);
    CHECK(fileData(personal + "/gamma.desktop").contains("Hidden=true"));
    sysList = systemStartupEntries(personal, systemDirs);
    CHECK(sysList.rows[startupRow(sysList, "gamma.desktop")][1] == "已禁用（个人覆盖）");
    CHECK(setSystemStartup(personal, "gamma.desktop", true, systemDirs).isEmpty());
    CHECK(fileData(sysB + "/gamma.desktop") == gammaData);
    CHECK(fileData(personal + "/gamma.desktop").contains("Hidden=false"));
    sysList = systemStartupEntries(personal, systemDirs);
    CHECK(sysList.rows[startupRow(sysList, "gamma.desktop")][1] == "已启用（个人覆盖）");

    CHECK(setSystemStartup(personal, "missing.desktop", true, systemDirs) == "找不到系统启动项");
    CHECK(!QFileInfo::exists(personal + "/missing.desktop"));
    CHECK(!setSystemStartup(personal, "../outside.desktop", true, systemDirs).isEmpty());
    CHECK(!setSystemStartup(personal, "notes.txt", true, systemDirs).isEmpty());

    CHECK(QFile::link(sysB + "/delta.desktop", personal + "/delta.desktop"));
    sysList = systemStartupEntries(personal, systemDirs);
    CHECK(sysList.rows[startupRow(sysList, "delta.desktop")][1] == "个人覆盖异常");
    CHECK(!setSystemStartup(personal, "delta.desktop", true, systemDirs).isEmpty());
    CHECK(QFileInfo(personal + "/delta.desktop").isSymLink());
    CHECK(fileData(sysB + "/delta.desktop") == deltaData);
    CHECK(!removeStartup(personal, "delta.desktop").isEmpty());
    return 0;
}

static int powerReadings(const QString &dir) {
    auto write = [&](QString zone, QString name, QByteArray value) {
        const auto folder = dir + "/intel-rapl:" + zone;
        QFile f(folder + '/' + name);
        return QDir().mkpath(folder) && f.open(QFile::WriteOnly) && f.write(value) == value.size();
    };
    CHECK(write("0", "name", "package-0"));
    CHECK(write("0", "max_energy_range_uj", "100000000"));
    CHECK(write("0", "energy_uj", "1000000"));
    CHECK(write("0:0", "name", "core") && write("0:0", "energy_uj", "2000000"));
    CHECK(write("1", "name", "package-1") && write("1", "energy_uj", "1000000"));
    PackageEnergy meter(dir);
    bool denied = false;
    CHECK(meter.sample(0, denied) < 0 && !denied);
    CHECK(write("0", "energy_uj", "11000000") && write("1", "energy_uj", "3500000"));
    CHECK(write("0:0", "energy_uj", "5000000"));
    CHECK(meter.sample(.5, denied) == 25.);
    CHECK(write("0", "energy_uj", "96000000") && meter.sample(0, denied) < 0);
    CHECK(write("0", "energy_uj", "1000000") && meter.sample(1, denied) == 5.);
    CHECK(write("0", "energy_uj", "invalid") && meter.sample(1, denied) < 0);
    CHECK(write("0", "energy_uj", "22000000") && meter.sample(1, denied) < 0);
    CHECK(write("0", "energy_uj", "1000000") && meter.sample(1, denied) < 0);
    PowerIntervals parser;
    CHECK(parser.parse("    1.000000;8.50;Joules;power/energy-pkg/;100000;100.00;;\n") == 8.5);
    CHECK(parser.parse("2.250000;10.00;Joules;power/energy-pkg/;100000;100.00;;") == 8.);
    CHECK(parser.parse("3.25;<not supported>;Joules;power/energy-pkg/") < 0);
    CHECK(parser.parse("4.25;1.50;Joules;power/energy-pkg/") == 1.5);
    CHECK(parser.parse("5.25;95;Joules;power/energy-ram/") < 0);
    return 0;
}

static int devices(const QString &dir) {
    CHECK(powerReadings(dir) == 0);
    Sample s;
    s.time = QDateTime::currentMSecsSinceEpoch();
    s.cpu = 30;
    s.cores = {{0, 40, 3200, 0, 46}, {1, -1, -1, 1}, {4, 20, 2800, 0, 46}, {5, -1, 2600, 1}};
    auto physical = s.physicalCores();
    CHECK(physical.size() == 2 && physical[0].usage == 30 && physical[0].mhz == 3000);
    CHECK(physical[1].usage == -1 && physical[1].mhz == 2600);
    CHECK(physical[0].temp == 46 && physical[1].temp == -1);
    s.cores[0].primary = -1;
    CHECK(s.physicalCores().isEmpty());

    const QByteArray intel = "drm-pdev:\t0000:00:02.0\ndrm-client-id:\t";
    const QByteArray other = "drm-pdev:\t0000:01:00.0\ndrm-client-id:\t";
    DrmEngines before, after;
    before.add(intel + "5\ndrm-engine-render: 100 ns\ndrm-engine-copy: 200 ns");
    before.add(intel + "6\ndrm-engine-render: 400 ns");
    before.add(other + "5\ndrm-engine-render: 100 ns");
    after.add(intel + "5\ndrm-engine-render: 300 ns\ndrm-engine-copy: 450 ns");
    after.add(intel + "5\ndrm-engine-render: 300 ns\ndrm-engine-copy: 450 ns");
    after.add(intel + "6\ndrm-engine-render: 500 ns");
    after.add(intel + "7\ndrm-engine-render: 5000 ns");
    after.add(other + "5\ndrm-engine-render: 800 ns");
    Graphics detail;
    CHECK(after.usage("0000:00:02.0", before, 1000, &detail) == 30);
    CHECK(detail.engines["render"] == 30 && detail.engines["copy"] == 25 && detail.clients == 3);
    CHECK(after.usage("0000:01:00.0", before, 1000) == 70);
    CHECK(after.usage("0000:01:00.0", before, 0) == -1);
    CHECK(before.usage("0000:00:02.0", after, 1000) == -1);
    CHECK(after.usage("0000:00:02.0", {}, 1000) == -1);

    Disk disk;
    const DiskCounters start{100, 200, 300, 20, 10, 15, 40};
    const DiskCounters end{1100, 2200, 800, 40, 15, 25, 60};
    disk.setCounters(start, nullptr, 1);
    CHECK(disk.readIops == -1 && disk.readLatency == -1 && disk.writeBytes == 200);
    disk.setCounters(end, &start, 2);
    CHECK(disk.read == 500 && disk.write == 1000 && disk.busy == 25);
    CHECK(disk.readIops == 10 && disk.writeIops == 2.5);
    CHECK(disk.readLatency == 0.5 && disk.writeLatency == 4);
    disk.setCounters(end, &end, 2);
    CHECK(disk.readIops == 0 && disk.writeIops == 0 && disk.readLatency == -1 && disk.writeLatency == -1);
    disk.setCounters(start, &end, 2);
    CHECK(disk.readIops == -1 && disk.writeLatency == -1 && disk.busy == -1);

    s.disks = {{"sda", "A", 100000, 50, 10}, {"nvme0n1", "B", 200000, 15, 25}};
    Graphics a, b;
    a.id = "0000:00:02.0";
    b.id = "0000:01:00.0";
    a.usage = 30;
    b.usage = 70;
    s.gpus = {a, b};
    CHECK(s.metric(2) == 100 && s.metric(2, "sda") == 60 && s.metric(2, "nvme0n1") == 40);
    CHECK(s.metric(2, "missing") == -1 && s.metric(4, a.id) == 30 && s.metric(4, b.id) == 70);
    const auto folder = dir + "/devices";
    CHECK(QDir().mkpath(folder));
    sqlite3 *legacy = nullptr;
    CHECK(sqlite3_open(QFile::encodeName(folder + "/activity.sqlite3"), &legacy) == SQLITE_OK);
    CHECK(sqlite3_exec(legacy,
                       "CREATE TABLE samples(t INTEGER PRIMARY KEY,cpu REAL,ram REAL,io REAL,net REAL,"
                       "gpu REAL,top BLOB);"
                       "INSERT INTO samples VALUES ((strftime('%s','now')-10)*1000,50,40,30,20,10,'[]');",
                       nullptr, nullptr, nullptr) == SQLITE_OK);
    sqlite3_close(legacy);
    History h(folder);
    CHECK(h.ready());
    auto migrated = h.range(0, 0);
    CHECK(migrated.size() == 1 && migrated.first().value == 50);
    CHECK(h.range(0, 2).size() == 1 && h.range(0, 2).first().value == 30);
    CHECK(h.range(0, 4).empty());
    {
        sqlite3 *check = nullptr;
        CHECK(sqlite3_open(QFile::encodeName(folder + "/activity.sqlite3"), &check) == SQLITE_OK);
        sqlite3_stmt *info = nullptr;
        CHECK(sqlite3_prepare_v2(check, "PRAGMA table_info(samples)", -1, &info, nullptr) == SQLITE_OK);
        int columns = 0;
        bool gpu = false, top = false;
        while (sqlite3_step(info) == SQLITE_ROW) {
            ++columns;
            QByteArray name = reinterpret_cast<const char *>(sqlite3_column_text(info, 1));
            gpu = gpu || name == "gpu";
            top = top || name == "top";
        }
        sqlite3_finalize(info);
        sqlite3_close(check);
        CHECK(columns == 6 && !gpu && top);
    }
    CHECK(h.save(s));
    CHECK(h.range(0, 0).size() == 2 && h.range(0, 2).size() == 2 && h.range(0, 2).last().value == 100);
    CHECK(h.range(0, 4).empty());
    s.time += 5100;
    std::reverse(s.gpus.begin(), s.gpus.end());
    s.gpus.first().usage = 0;
    s.disks.removeFirst();
    s.disks.first().read = -1;
    CHECK(h.save(s));
    auto diskA = h.range(0, 2, "sda"), diskB = h.range(0, 2, "nvme0n1");
    CHECK(diskA.size() == 1 && diskA.first().value == 60);
    CHECK(diskB.size() == 2 && diskB.first().value == 40 && diskB.last().value == -1);
    auto gpuA = h.range(0, 4, a.id), gpuB = h.range(0, 4, b.id);
    CHECK(gpuA.size() == 2 && gpuA.last().value == 30);
    CHECK(gpuB.size() == 2 && gpuB.first().value == 70 && gpuB.last().value == 0);
    s.time += 86401000;
    CHECK(h.save(s) && h.range(0, 4, b.id).size() == 1 && h.range(0, 2, "sda").empty());
    CHECK(h.range(0, 4).empty());
    CHECK(h.clear() && h.range(0, 4, a.id).empty() && h.range(0, 2, "nvme0n1").empty());
    return 0;
}

static int backend(const QString &dir) {
    CHECK(devices(dir) == 0);
    CHECK(!parseStat("bad").has_value());
    auto stat = parseStat("42 (a ) tricky) R 1 2 3 4 5 6 7 8 9 10 15 20 13 14 15 5 7 18 12345 20 80");
    CHECK(stat && stat->name == "a ) tricky" && stat->ticks == 35 && stat->nice == 5 && stat->threads == 7 &&
          stat->start == 12345);
    Collector c;
    auto initial = c.sample();
    QTest::qWait(170);
    auto s = c.sample();
    CHECK(initial.cpu == -1 && s.cpu >= 0 && s.cpu <= 100 && !s.cores.isEmpty() && s.memory() > 0 &&
          s.memory() <= 100);
    CHECK(s.threads >= s.tasks.size() && s.tasks.size() > 0);
    CHECK(initial.cpuUser < 0 && initial.contextRate < 0 && s.cpuUser >= 0 && s.cpuSystem >= 0);
    CHECK(s.cpuUser + s.cpuSystem <= 100.001 && s.load1 >= 0 && s.irqRate >= 0 && s.contextRate >= 0);
    qInfo() << "CPU" << s.cpu << "physical" << s.physicalCores().size() << "logical" << s.cores.size()
            << "MHz" << s.mhz << "temp" << s.temp << "RAM" << s.memory() << "tasks" << s.tasks.size();
    qInfo() << "CPU user/system/iowait" << s.cpuUser << s.cpuSystem << s.cpuWait << "load" << s.load1
            << "interrupts/s" << s.irqRate << "switches/s" << s.contextRate << "base MHz" << s.baseMhz;
    qInfo() << "CPU package power" << s.cpuPower << "permission required" << s.powerDenied
            << "session authorization available" << PowerSession().available();
    if (QFile::exists("/sys/class/powercap/intel-rapl:0/energy_uj") &&
        access("/sys/class/powercap/intel-rapl:0/energy_uj", R_OK) != 0 && errno == EACCES)
        CHECK(s.powerDenied && s.cpuPower < 0);
    for (const auto &core : s.physicalCores())
        qInfo() << "core" << core.id << "temperature" << core.temp;
    for (const auto &disk : s.disks) {
        CHECK(!QFile::exists("/sys/class/block/" + disk.name + "/partition"));
        CHECK(disk.used <= disk.mounted && disk.available <= disk.mounted);
        qInfo() << "disk" << disk.name << disk.model << sizeText(disk.size) << disk.read << disk.write
                << "busy" << disk.busy << "IOPS" << disk.readIops << disk.writeIops << "temp" << disk.temp
                << "mounted/used/available" << sizeText(disk.mounted) << sizeText(disk.used)
                << sizeText(disk.available);
    }
    QSet<QString> seen;
    for (const auto &gpu : s.gpus) {
        CHECK(!seen.contains(gpu.id) && gpu.usage >= -1 && gpu.usage <= 100);
        seen.insert(gpu.id);
        qInfo() << "GPU" << gpu.kind << gpu.id << gpu.driver << gpu.name << gpu.usage << "estimated"
                << gpu.estimated << "MHz" << gpu.mhz << "VRAM" << sizeText(gpu.total) << "memory MHz"
                << gpu.memoryMhz << "encode/decode" << gpu.encoder << gpu.decoder << "RC6" << gpu.rc6
                << "engines" << gpu.engines << "clients" << gpu.clients << "PCIe" << gpu.pcieGen
                << gpu.pcieWidth << "pstate" << gpu.pstate;
    }
    TaskModel model;
    model.rebuild(s.tasks);
    CHECK(model.rowCount() == s.tasks.size());
    model.mode = 2;
    model.rebuild(s.tasks);
    CHECK(model.rowCount() == s.tasks.size());
    model.mode = 1;
    model.rebuild(s.tasks);
    for (auto &r : model.rows)
        CHECK(r.task.uid == getuid());
    model.filter = "no-such-process-716911638";
    model.rebuild(s.tasks);
    CHECK(model.rows.empty());
    const auto ms = s.time;
    {
        History history(dir);
        CHECK(history.ready());
        CHECK(history.save(s));
        CHECK(history.save(s));
        CHECK(history.range(ms - 1000, 0).size() == 1);
    }
    {
        History history(dir);
        CHECK(!history.leaders(ms).empty());
        s.time += 86401000;
        CHECK(history.save(s));
        CHECK(history.range(0, 1).size() == 1);
        CHECK(history.clear() && history.range(0, 1).empty());
    }
    const auto path = dir + "/sample.desktop";
    QFile test(path);
    CHECK(test.open(QIODevice::WriteOnly));
    test.write("[Desktop Entry]\nType=Application\nName=Temporary\nHidden=true\nExec=true\n[Desktop Action "
               "sample]\nName=Test\n");
    test.close();
    CHECK(startupEntries(dir).rows.first()[1] == "已禁用");
    CHECK(setStartup(dir, "sample.desktop", true).isEmpty());
    CHECK(startupEntries(dir).rows.first()[1] == "已启用");
    CHECK(setStartup(dir, "../sample.desktop", false).size() > 0);
    CHECK(test.open(QIODevice::ReadOnly));
    CHECK(test.readAll().contains("Exec=true\n[Desktop Action sample]\nName=Test"));
    auto me = taskByPid(getpid());
    CHECK(me && !me->manageable());
    CHECK(!act(*me, Action::Stop).isEmpty());
    CHECK(holders(path, {*me}).rows.size() == 1);
    CHECK(!holders(dir, {*me}).rows.empty());
    test.close();
    CHECK(holders(path, {*me}).rows.empty());
    QProcess child;
    child.start("/usr/bin/sleep", {"15"});
    CHECK(child.waitForStarted());
    auto p = taskByPid(child.processId());
    CHECK(p && p->manageable());
    auto wrong = *p;
    wrong.start++;
    CHECK(!act(wrong, Action::Terminate).isEmpty());
    CHECK(act(*p, Action::Stop).isEmpty());
    CHECK(QTest::qWaitFor(
        [&] {
            auto t = taskByPid(p->pid);
            return t && t->state == 'T';
        },
        1000));
    CHECK(act(*p, Action::Continue).isEmpty());
    CHECK(QTest::qWaitFor(
        [&] {
            auto t = taskByPid(p->pid);
            return t && t->state != 'T';
        },
        1000));
    CHECK(act(*p, Action::Nice, 19).isEmpty());
    CHECK(taskByPid(p->pid)->nice == 19);
    CHECK(act(*p, Action::Affinity, 0, {sched_getcpu()}).isEmpty());
    CHECK(!act(*p, Action::Affinity).isEmpty());
    CHECK(act(*p, Action::Terminate).isEmpty());
    CHECK(child.waitForFinished(2000));
    CHECK(!act(*p, Action::Continue).isEmpty());
    auto network = sockets();
    auto svc = services(false);
    qInfo() << "Sockets" << network.rows.size() << network.error << "user services" << svc.rows.size()
            << svc.error;
    return 0;
}

static int packagesBackend(const QString &root) {
    CHECK(validPackageName("pacman"));
    CHECK(validPackageName("python-materialyoucolor"));
    CHECK(validPackageName("linuxqq"));
    CHECK(validPackageName("foo@bar+git_1.2-3"));
    CHECK(!validPackageName(""));
    CHECK(!validPackageName("-Syu"));
    CHECK(!validPackageName(".hidden"));
    CHECK(!validPackageName("foo bar"));
    CHECK(!validPackageName("core/pacman"));
    CHECK(!validPackageName("foo;rm"));
    CHECK(!validPackageName(QString(201, 'a')));
    CHECK(packageSource(false) == "官方仓库");
    CHECK(packageSource(false, "core") == "官方仓库 · core");
    CHECK(packageSource(true, "aur") == "AUR");

    const QStringList names{"pacman", "yay", "pacman", "-bad", "foo bar"};
    CHECK(packageCommand(PackageAction::Install, names) == QStringList({"yay", "-S", "pacman", "yay"}));
    CHECK(packageCommand(PackageAction::Upgrade, names) == QStringList({"yay", "-S", "pacman", "yay"}));
    CHECK(packageCommand(PackageAction::Remove, names) == QStringList({"yay", "-Rns", "pacman", "yay"}));
    CHECK(packageCommand(PackageAction::Install, {"-bad"}).isEmpty());
    CHECK(packageCommand(PackageAction::Remove, {}).isEmpty());
    CHECK(packageCommand(PackageAction::UpgradeSystem) == QStringList({"yay", "-Syu"}));
    CHECK(packageCommand(PackageAction::UpgradeAur) == QStringList({"yay", "-Sua"}));
    CHECK(packageCommand(PackageAction::RefreshDatabase) == QStringList({"yay", "-Sy"}));
    CHECK(packageCommand(PackageAction::CleanCache) == QStringList({"yay", "-Sc"}));
    CHECK(packageCommandText({"yay", "-Rns", "pacman"}) == "yay -Rns pacman");

    const auto foreign = parseForeignPackages("yay 13.1.0-1\nlinuxqq 5:3.2-1\n\nbad\n");
    CHECK(foreign == QSet<QString>({"yay", "linuxqq"}));
    const auto installed =
        parseInstalledPackages("zlib 1:1.3.1-2\npacman 7.1.0-1\ninvalid\npacman duplicate\n", foreign);
    CHECK(installed.size() == 2);
    CHECK(installed[0].name == "pacman" && installed[0].version == "7.1.0-1" && !installed[0].aur);
    CHECK(installed[1].name == "zlib" && installed[1].version == "1:1.3.1-2" && !installed[1].aur);
    const auto installedAur = parseInstalledPackages("yay 13.1.0-1\nzlib 1:1.3.1-2\n", foreign);
    CHECK(installedAur.size() == 2 && installedAur[0].name == "yay" && installedAur[0].aur &&
          !installedAur[1].aur);

    const auto updates = parsePackageUpdates(
        "mesa 25.0-1 -> 25.0.2-1 [2d]\nyay 13.1.0-1 -> 13.2.0-1 [3h]\nbroken line\n", foreign);
    CHECK(updates.size() == 2);
    CHECK(updates[0].name == "mesa" && updates[0].currentVersion == "25.0-1" &&
          updates[0].newVersion == "25.0.2-1" && !updates[0].aur);
    CHECK(updates[1].name == "yay" && updates[1].currentVersion == "13.1.0-1" &&
          updates[1].newVersion == "13.2.0-1" && updates[1].aur);

    const auto found = parsePackageSearch("core/pacman 7.1.0.r9.g54d9411-4 (970.0 KiB 5.0 MiB) (Installed)\n"
                                          "    A library-based package manager with dependency support\n"
                                          "aur/yay 13.1.0-1 (+1290 4.72) \n"
                                          "    Yet another AUR helper\n"
                                          "multilib/lib32-foo 1.0-1 (0.1 MiB 0.2 MiB)\n"
                                          "    First description line\n"
                                          "    second line\n");
    CHECK(found.size() == 3);
    CHECK(found[0].name == "pacman" && found[0].version == "7.1.0.r9.g54d9411-4" &&
          found[0].repository == "core" && found[0].installed && !found[0].aur &&
          found[0].description == "A library-based package manager with dependency support");
    CHECK(found[1].name == "yay" && found[1].version == "13.1.0-1" && found[1].repository == "aur" &&
          !found[1].installed && found[1].aur && found[1].description == "Yet another AUR helper");
    CHECK(found[2].name == "lib32-foo" && found[2].repository == "multilib" && !found[2].aur &&
          !found[2].installed && found[2].description == "First description line second line");
    CHECK(packageSource(found[0].aur, found[0].repository) == "官方仓库 · core");
    CHECK(packageSource(found[1].aur, found[1].repository) == "AUR");

    const auto stubDir = root + "/yay-stub";
    CHECK(QDir().mkpath(stubDir));
    const auto log = root + "/yay-stub.log";
    const auto stub = stubDir + "/yay";
    const QByteArray script =
        "#!/bin/sh\n"
        "printf '%s|%s\\n' \"$LC_ALL\" \"$*\" >> '" +
        log.toUtf8() +
        "'\n"
        "case \"$1\" in\n"
        "  -Q) printf 'zlib 1:1.3.1-2\\npacman 7.1.0-1\\n' ;;\n"
        "  -Qm) printf 'yay 13.1.0-1\\n' ;;\n"
        "  -Qu) printf 'mesa 25.0-1 -> 25.0.2-1 [2d]\\nyay 13.1.0-1 -> 13.2.0-1 [3h]\\n' ;;\n"
        "  -Ss) printf 'core/pacman 7.1.0-1 (2.5 MiB) (Installed)\\n    Package manager\\naur/yay "
        "13.1.0-1 (+1 2.00)\\n    AUR helper\\n' ;;\n"
        "  *) exit 2 ;;\n"
        "esac\n";
    CHECK(writeFile(stub, script));
    CHECK(QFile::setPermissions(stub, QFileDevice::ReadOwner | QFileDevice::WriteOwner |
                                          QFileDevice::ExeOwner | QFileDevice::ReadGroup |
                                          QFileDevice::ExeGroup | QFileDevice::ReadOther |
                                          QFileDevice::ExeOther));
    const auto oldPath = qgetenv("PATH");
    qputenv("PATH", stubDir.toUtf8() + ':' + oldPath);
    const auto local = readLocalPackages();
    CHECK(local.installedError.isEmpty() && local.updatesError.isEmpty());
    CHECK(local.installed.size() == 2);
    CHECK(local.installed[0].name == "pacman" && !local.installed[0].aur);
    CHECK(local.installed[1].name == "zlib" && !local.installed[1].aur);
    CHECK(local.updates.size() == 2);
    CHECK(local.updates[0].name == "mesa" && !local.updates[0].aur &&
          local.updates[0].newVersion == "25.0.2-1");
    CHECK(local.updates[1].name == "yay" && local.updates[1].aur &&
          local.updates[1].newVersion == "13.2.0-1");
    const auto searched = searchPackages("yay");
    CHECK(searched.error.isEmpty() && searched.items.size() == 2);
    CHECK(searched.items[0].name == "pacman" && searched.items[0].installed && !searched.items[0].aur);
    CHECK(searched.items[1].name == "yay" && searched.items[1].aur);
    const auto before = fileData(log);
    const auto blank = searchPackages("  ");
    CHECK(blank.items.isEmpty() && blank.error.isEmpty() && fileData(log) == before);
    const auto logText = QString::fromUtf8(fileData(log));
    CHECK(logText.contains("C|-Q\n") && logText.contains("C|-Qm\n") &&
          logText.contains("C|-Qu --color never\n") && logText.contains("C|-Ss --color never -- yay\n"));
    qputenv("PATH", oldPath);
    return 0;
}

static int terminalBackend() {
    TerminalWidget t;
    t.resize(720, 320);
    t.show();
    int finishes = 0, exitCode = -1;
    bool normal = false;
    t.finished = [&](int code, bool ok) {
        ++finishes;
        exitCode = code;
        normal = ok;
    };
    QString error;
    CHECK(!t.start({}, &error) && !error.isEmpty());
    error.clear();
    CHECK(t.start(
        {"sh", "-c", "printf '\\033[31mred\\033[0m alpha\\n'; read line; printf 'got:%s\\n' \"$line\""},
        &error));
    CHECK(t.running());
    CHECK(QTest::qWaitFor([&] { return t.screenText().contains("red alpha"); }, 3000));
    CHECK(t.screenText().contains("$ sh -c"));
    CHECK(!t.start({"sh", "-c", "true"}, &error) && !error.isEmpty());
    QTest::keyClicks(&t, "ok");
    QTest::keyClick(&t, Qt::Key_Return);
    CHECK(QTest::qWaitFor([&] { return finishes == 1 && !t.running(); }, 3000));
    CHECK(exitCode == 0 && normal && t.screenText().contains("got:ok"));

    error.clear();
    finishes = 0;
    CHECK(t.start({"sh", "-c", "read line; printf 'ime:%s\\n' \"$line\""}, &error));
    QInputMethodEvent ime;
    ime.setCommitString("中文");
    QApplication::sendEvent(&t, &ime);
    QTest::keyClick(&t, Qt::Key_Return);
    CHECK(QTest::qWaitFor([&] { return finishes == 1 && !t.running(); }, 3000));
    CHECK(normal && t.screenText().contains("ime:中文"));

    error.clear();
    finishes = 0;
    CHECK(t.start({"/usr/bin/sleep", "10"}, &error));
    CHECK(t.running());
    t.resize(560, 220);
    QTest::qWait(40);
    CHECK(t.running());
    t.sendInterrupt();
    CHECK(QTest::qWaitFor([&] { return finishes == 1 && !t.running(); }, 3000));
    CHECK(!normal && exitCode == SIGINT);
    t.close();
    return 0;
}

static int processCard() {
    ui::applyTheme(1);
    auto self = taskByPid(getpid());
    CHECK(self.has_value());
    Task me = *self;
    me.cpu = 12.5;
    me.rss = 128LL * 1024 * 1024;
    me.input = 1024 * 1024;
    me.output = 2 * 1024 * 1024;
    me.nice = 3;
    me.threads = 7;
    me.state = 'R';
    me.user = "tester";
    CHECK(me.start > 0);
    Task other = me;
    other.pid = 2147483000;
    other.start = 1;
    other.name = "Other";
    other.state = 'S';
    Sample s;
    s.time = QDateTime::currentMSecsSinceEpoch();
    s.uptime = me.start / double(sysconf(_SC_CLK_TCK)) + 600.0;
    s.total = 8LL * 1024 * 1024 * 1024;
    s.cpu = 20;
    s.tasks = {me, other};

    Processes p;
    p.resize(900, 620);
    p.show();
    CHECK(QTest::qWaitFor([&] { return p.isVisible(); }, 1000));
    QStringList messages;
    p.notify = [&](QString message) { messages << message; };
    auto snap = [&](const QString &name) {
        const auto dir = qEnvironmentVariable("PULSE_PREVIEW");
        if (!dir.isEmpty())
            p.grab().save(dir + "/" + name + ".png");
    };
    auto card = p.findChild<QFrame *>("processCard");
    auto cardMore = p.findChild<QWidget *>("cardMore");
    auto cardScroll = p.findChild<QScrollArea *>("cardScroll");
    auto cardCpuBar = p.findChild<QProgressBar *>("cardCpuBar");
    auto cardMemoryBar = p.findChild<QProgressBar *>("cardMemoryBar");
    auto cardFiles = p.findChild<QListWidget *>("cardFiles");
    auto cardEnd = p.findChild<QPushButton *>("cardEnd");
    auto cardClose = p.findChild<QPushButton *>("cardClose");
    auto detailButton = p.findChild<QPushButton *>("detail");
    auto view = p.findChild<QTableView *>("tasks");
    CHECK(card && cardMore && cardScroll && cardCpuBar && cardMemoryBar && cardFiles && cardEnd &&
          cardClose && detailButton && view);
    auto text = [&](const char *name) {
        auto *label = p.findChild<QLabel *>(name);
        return label ? label->text() : QString();
    };
    p.accept(s);
    QTest::qWait(20);
    CHECK(!card->isVisible());

    CHECK(p.reveal(me.pid));
    CHECK(card->isVisible() && !cardMore->isVisible() && !cardScroll->isVisible());
    CHECK(cardClose->isVisible() && cardClose->text() == "×" && cardClose->toolTip().contains("关闭"));
    CHECK(text("cardName") == me.name && text("cardState") == "运行中");
    CHECK(text("cardMeta").contains("PID " + QString::number(me.pid)) &&
          text("cardMeta").contains("tester") && text("cardMeta").contains("已运行") &&
          !text("cardMeta").contains("—"));
    CHECK(text("cardCpu") == percent(me.cpu) && cardCpuBar->value() == 125);
    CHECK(text("cardMemory") == sizeText(me.rss) &&
          cardMemoryBar->value() == qRound(100.0 * me.rss / s.total * 10.0));
    CHECK(text("cardDiskRead") == sizeText(me.input, true) &&
          text("cardDiskWrite") == sizeText(me.output, true));
    CHECK(text("cardThreads") == "7" && text("cardNice") == "3");
    const auto exe = QFileInfo(QString("/proc/%1/exe").arg(me.pid)).readSymLink();
    CHECK(!exe.isEmpty() && text("cardPath") == exe);
    QRect cardRect(card->mapTo(&p, QPoint()), card->size());
    QRect pageRect(p.rect());
    CHECK(pageRect.contains(cardRect) && cardRect.right() > p.width() / 2 &&
          cardRect.bottom() > p.height() / 2);
    auto detailRect = QRect(detailButton->mapTo(&p, QPoint()), detailButton->size());
    CHECK(cardRect.top() >= detailRect.bottom());
    CHECK(!cardEnd->isEnabled());
    CHECK(detailButton->isEnabled() && detailButton->text() == "查看详情");
    QTest::qWait(20);
    snap("card-compact");

    view->selectAll();
    QCoreApplication::processEvents();
    CHECK(!card->isVisible() && !detailButton->isEnabled());
    view->clearSelection();
    CHECK(!card->isVisible());
    CHECK(p.reveal(me.pid));
    CHECK(card->isVisible());

    const int compactHeight = card->height();
    detailButton->click();
    CHECK(card->isVisible() && cardMore->isVisible() && cardScroll->isVisible());
    CHECK(detailButton->text() == "收起详情");
    CHECK(card->height() > compactHeight);
    CHECK(text("cardPpid").startsWith(QString::number(me.ppid)));
    CHECK(!text("cardStarted").isEmpty() && text("cardStarted") != "—");
    CHECK(text("cardCmdline").contains("monitor_tests"));
    CHECK(text("cardFilesTitle").startsWith("打开的文件与目录") && cardFiles->count() > 0);
    cardRect = QRect(card->mapTo(&p, QPoint()), card->size());
    CHECK(pageRect.contains(cardRect));
    snap("card-expanded");

    int meRow = -1;
    for (int i = 0; i < view->model()->rowCount(); ++i)
        if (view->model()->index(i, 2).data().toInt() == me.pid)
            meRow = i;
    CHECK(meRow >= 0);
    const auto meIndex = view->model()->index(meRow, 0);
    CHECK(
        QMetaObject::invokeMethod(view, "doubleClicked", Qt::DirectConnection, Q_ARG(QModelIndex, meIndex)));
    CHECK(!cardMore->isVisible() && detailButton->text() == "查看详情");
    detailButton->click();
    CHECK(cardMore->isVisible());
    snap("card-expanded-light");

    Task updated = me;
    updated.cpu = 42.0;
    updated.rss = 256LL * 1024 * 1024;
    updated.input = 0;
    updated.output = 512 * 1024;
    updated.threads = 9;
    updated.nice = 10;
    updated.state = 'S';
    Sample next = s;
    next.time += 1000;
    next.uptime += 1;
    next.tasks = {updated, other};
    p.accept(next);
    CHECK(card->isVisible() && cardMore->isVisible());
    CHECK(text("cardCpu") == "42.0%" && cardCpuBar->value() == 420);
    CHECK(text("cardMemory") == sizeText(updated.rss));
    CHECK(text("cardDiskRead") == sizeText(0, true) &&
          text("cardDiskWrite") == sizeText(updated.output, true));
    CHECK(text("cardThreads") == "9" && text("cardNice") == "10" && text("cardState") == "睡眠");
    CHECK(text("cardMeta").contains("tester"));

    CHECK(p.reveal(other.pid));
    CHECK(card->isVisible() && !cardMore->isVisible() && detailButton->text() == "查看详情");
    CHECK(text("cardName") == "Other" && text("cardPath") == "路径不可用");

    QProcess child;
    child.start("/usr/bin/sleep", {"30"});
    CHECK(child.waitForStarted(1500));
    auto sleeping = taskByPid(child.processId());
    CHECK(sleeping && sleeping->manageable());
    Task childTask = *sleeping;
    childTask.cpu = 1.0;
    childTask.rss = 4LL * 1024 * 1024;
    Sample withChild = next;
    withChild.time += 1000;
    withChild.uptime += 1;
    withChild.tasks = {updated, childTask};
    p.accept(withChild);
    CHECK(p.reveal(childTask.pid));
    CHECK(card->isVisible() && text("cardName") == "sleep" && cardEnd->isEnabled());

    bool askSeen = false, defaultCancel = false;
    QString askTitle;
    QTimer askTimer;
    int attempts = 0;
    QObject::connect(&askTimer, &QTimer::timeout, [&] {
        auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
        if (!box) {
            if (++attempts < 200)
                return;
            askTimer.stop();
            return;
        }
        askSeen = true;
        askTitle = box->windowTitle();
        defaultCancel = box->defaultButton() == box->button(QMessageBox::Cancel);
        askTimer.stop();
        if (auto *cancel = box->button(QMessageBox::Cancel))
            cancel->click();
        else
            box->reject();
    });
    askTimer.start(10);
    cardEnd->click();
    askTimer.stop();
    CHECK(askSeen && askTitle == "结束任务" && defaultCancel);
    CHECK(taskByPid(childTask.pid).has_value());
    child.kill();
    CHECK(child.waitForFinished(2000));
    CHECK(!taskByPid(childTask.pid).has_value());

    const Identity childId = childTask.id();
    Sample afterExit = withChild;
    afterExit.time += 1000;
    afterExit.uptime += 1;
    afterExit.tasks = {updated};
    p.accept(afterExit);
    CHECK(!card->isVisible());
    CHECK(messages.contains("所选进程已结束"));
    CHECK(!p.reveal(childId.first));

    messages.clear();
    CHECK(p.reveal(updated.pid));
    CHECK(card->isVisible() && !cardMore->isVisible());
    p.inspectPid(updated.pid);
    CHECK(card->isVisible() && cardMore->isVisible() && detailButton->text() == "收起详情");
    p.inspectPid(2147483000);
    CHECK(messages.contains("进程已结束"));

    cardClose->click();
    CHECK(!card->isVisible() && !cardMore->isVisible());
    CHECK(view->selectionModel()->selectedRows().isEmpty() &&
          !view->selectionModel()->currentIndex().isValid());
    CHECK(!detailButton->isEnabled());
    CHECK(p.reveal(updated.pid));
    CHECK(card->isVisible() && !cardMore->isVisible() && !cardScroll->isVisible() &&
          detailButton->text() == "查看详情");
    cardClose->click();
    CHECK(!card->isVisible());
    CHECK(!p.reveal(2147483000));
    p.close();
    return 0;
}

int main(int argc, char **argv) {
    QTemporaryDir dir;
    CHECK(dir.isValid());
    qputenv("XDG_DATA_HOME", dir.path().toUtf8());
    qputenv("XDG_CONFIG_HOME", dir.path().toUtf8());
    const auto systemConfigRoot = dir.path() + "/system-config";
    qputenv("XDG_CONFIG_DIRS", systemConfigRoot.toUtf8());
    QApplication app(argc, argv);
    app.setOrganizationName("xmn-tests");
    app.setApplicationName("xmn-monitor-tests");
    app.setApplicationDisplayName("Nyamonitor");
    app.setStyle("Fusion");
    app.setWindowIcon(QIcon(":/xmn-monitor.png"));
    QFont f({"Noto Sans", "Noto Sans CJK SC", "sans-serif"});
    f.setPixelSize(13);
    app.setFont(f);
    CHECK(!app.windowIcon().pixmap(32).isNull());
    CHECK(!app.windowIcon().pixmap(128).isNull());
    CHECK(processCard() == 0);
    CHECK(packagesBackend(dir.path()) == 0);
    CHECK(terminalBackend() == 0);
    CHECK(backend(dir.path()) == 0);
    CHECK(startups(dir.path()) == 0);
    const auto uiAutostart = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + "/autostart";
    const auto uiSystemAutostart = systemConfigRoot + "/autostart";
    CHECK(writeFile(uiAutostart + "/alpha.desktop", desktopFile("个人甲", true, {}, "个人甲")));
    CHECK(writeFile(uiAutostart + "/beta.desktop", desktopFile("个人乙", false)));
    CHECK(writeFile(uiSystemAutostart + "/gamma.desktop", desktopFile("系统丙", false)));
    CHECK(writeFile(uiSystemAutostart + "/delta.desktop", desktopFile("系统丁", true)));
    QSettings().setValue("interval", 500);
    QSettings().setValue("theme", 1);
    Window w;
    CHECK(w.windowTitle() == "Nyamonitor");
    if (app.platformName() == "wayland")
        w.setAttribute(Qt::WA_DontShowOnScreen);
    w.show();
    CHECK(QTest::qWaitFor([&] { return w.hasData(); }, 5000));
    auto brand = w.findChild<QLabel *>("brand");
    CHECK(brand && brand->text() == "Nya");
    auto side = w.findChild<QFrame *>("side");
    CHECK(side);
    for (auto *label : side->findChildren<QLabel *>())
        CHECK(!label->text().contains(QSysInfo::prettyProductName()));
    const auto output = qEnvironmentVariable("PULSE_PREVIEW");
    auto snap = [&](QString id) {
        if (!output.isEmpty())
            w.grab().save(output + "/" + id + ".png");
    };
    if (!output.isEmpty())
        QTest::qWait(3700);
    snap("tasks");
    auto search = w.findChild<QLineEdit *>("search");
    auto tasks = w.findChild<QTableView *>("tasks");
    auto pause = w.findChild<QPushButton *>("pause");
    CHECK(search && tasks && pause && tasks->model()->rowCount() > 0);
    pause->click();
    search->setText("no-such-process-716911638");
    CHECK(tasks->model()->rowCount() == 0);
    search->clear();
    CHECK(tasks->model()->rowCount() > 0);
    int selfRow = 0;
    while (selfRow < tasks->model()->rowCount() &&
           tasks->model()->index(selfRow, 2).data().toInt() != getpid())
        ++selfRow;
    CHECK(selfRow < tasks->model()->rowCount());
    tasks->selectRow(selfRow);
    int pid = tasks->model()->index(selfRow, 2).data().toInt();
    tasks->horizontalHeader()->setSortIndicator(5, Qt::AscendingOrder);
    CHECK(tasks->selectionModel()->selectedRows(2).size() == 1 &&
          tasks->selectionModel()->selectedRows(2).first().data().toInt() == pid);
    tasks->horizontalHeader()->setSortIndicator(4, Qt::DescendingOrder);
    pause->click();
    QTest::qWait(500);
    CHECK(tasks->selectionModel()->selectedRows(2).size() == 1 &&
          tasks->selectionModel()->selectedRows(2).first().data().toInt() == pid);
    auto mode = w.findChild<QButtonGroup *>("modes");
    CHECK(mode);
    mode->button(2)->click();
    CHECK(tasks->model()->rowCount() > 0);
    mode->button(0)->click();
    auto locateButton = w.findChild<QPushButton *>("locate");
    auto detailButton = w.findChild<QPushButton *>("detail");
    QPushButton *endButton = nullptr;
    for (auto *button : w.findChildren<QPushButton *>())
        if (button->text() == "结束任务")
            endButton = button;
    CHECK(locateButton && detailButton && endButton);
    CHECK(locateButton->isVisible() && locateButton->text() == "定位" && !locateButton->icon().isNull());
    CHECK(locateButton->mapTo(&w, QPoint()).x() < detailButton->mapTo(&w, QPoint()).x());
    CHECK(detailButton->mapTo(&w, QPoint()).x() < endButton->mapTo(&w, QPoint()).x());
    CHECK(locateButton->toolTip().contains("Esc"));
    auto processes = static_cast<Processes *>(tasks->parentWidget());
    CHECK(processes);
    int locateCalls = 0;
    auto savedLocate = processes->locateAction;
    processes->locateAction = [&] { ++locateCalls; };
    locateButton->click();
    CHECK(locateCalls == 1);
    processes->locateAction = savedLocate;
    processes->setLocating(true);
    CHECK(!locateButton->isEnabled() && locateButton->toolTip().contains("正在选择窗口"));
    processes->setLocating(false);
    CHECK(locateButton->isEnabled() && locateButton->toolTip().contains("Esc"));
    mode->button(2)->click();
    CHECK(tasks->model()->rowCount() > 0);
    CHECK(processes->reveal(pid));
    CHECK(mode->button(0)->isChecked());
    CHECK(tasks->selectionModel()->selectedRows(2).size() == 1 &&
          tasks->selectionModel()->selectedRows(2).first().data().toInt() == pid);
    CHECK(!processes->reveal(2147483000));
    auto processCard = w.findChild<QFrame *>("processCard");
    auto cardMore = w.findChild<QWidget *>("cardMore");
    CHECK(processCard && cardMore && processCard->isVisible());
    QRect pageRect(processes->mapTo(&w, QPoint()), processes->size());
    QRect cardRect(processCard->mapTo(&w, QPoint()), processCard->size());
    CHECK(pageRect.contains(cardRect));
    int windowPackageLoads = 0;
    auto windowPackages = static_cast<Packages *>(w.findChild<QWidget *>("packages"));
    CHECK(windowPackages && !windowPackages->isVisible());
    windowPackages->loader = [&windowPackageLoads] {
        ++windowPackageLoads;
        PackageSnapshot s;
        s.installed = {{"pacman", "7.1.0-1", false}, {"yay", "13.1.0-1", true}};
        s.updates = {{"mesa", "25.0-1", "25.0.2-1", false}, {"yay", "13.1.0-1", "13.2.0-1", true}};
        return s;
    };
    for (int i = 1; i <= 8; ++i) {
        w.navigate(i);
        QTest::qWait(140);
        if (i == 1)
            CHECK(!processCard->isVisible());
        if (i == 7) {
            auto *page = static_cast<Packages *>(w.findChild<QWidget *>("packages"));
            CHECK(page && page->isVisible());
            CHECK(windowPackageLoads == 0);
            auto refresh = page->findChild<QPushButton *>("packageRefresh");
            auto packageTable = page->findChild<QTableWidget *>("packageTable");
            auto packageStatus = page->findChild<QLabel *>("packageStatus");
            CHECK(refresh && packageTable && packageStatus);
            CHECK(packageTable->rowCount() == 0 && packageStatus->text().contains("点击「刷新列表」"));
            refresh->click();
            CHECK(QTest::qWaitFor(
                [&] {
                    return windowPackageLoads == 1 && packageTable->rowCount() == 2 && refresh->isEnabled();
                },
                3000));
            CHECK(packageStatus->text().contains("已安装 2 个包") &&
                  packageStatus->text().contains("AUR 1 个"));
        }
        if (i == 8) {
            bool hint = false;
            for (auto *label : w.findChildren<QLabel *>())
                if (label->isVisible() && label->text().contains("Ctrl+1 至 Ctrl+9"))
                    hint = true;
            CHECK(hint);
        }
        snap(QString::number(i));
        if (i == 2) {
            auto metrics = w.findChild<QComboBox *>("historyMetric");
            CHECK(metrics && metrics->count() >= 2);
            for (int j = 0; j < metrics->count(); ++j)
                CHECK(!metrics->itemText(j).contains("旧版"));
        }
        if (i != 1)
            continue;
        auto views = w.findChild<QButtonGroup *>("cpuViews");
        auto grid = w.findChild<QWidget *>("coreGrid");
        auto graph = w.findChild<QWidget *>("liveChart");
        auto metrics = w.findChild<QComboBox *>("historyMetric");
        auto details = w.findChild<QFrame *>("details");
        CHECK(views && metrics && grid && graph && grid->isVisible() && !graph->isVisible());
        CHECK(details && details->isVisible());
        auto hasDetail = [&](const QString &text) {
            for (auto label : details->findChildren<QLabel *>("small"))
                if (label->isVisible() && label->text() == text)
                    return true;
            return false;
        };
        CHECK(hasDetail("用户态") && hasDetail("上下文切换"));
        CHECK(hasDetail("CPU 功耗") && hasDetail("利用率") && hasDetail("速度"));
        auto viewport = grid->parentWidget();
        CHECK(viewport->mapTo(&w, QPoint(0, viewport->height())).y() <= details->mapTo(&w, QPoint()).y());
        auto access = w.findChild<QPushButton *>("powerAccess");
        auto stop = w.findChild<QPushButton *>("stopPower");
        CHECK(access && stop && !stop->isVisible());
        bool denied = false;
        PackageEnergy().sample(0, denied);
        CHECK(access->isVisible() == (denied && PowerSession().available()));
        auto sidebar = w.findChild<QAbstractButton *>("resource-0-");
        CHECK(sidebar && sidebar->mapTo(&w, QPoint()).x() < grid->mapTo(&w, QPoint()).x());
        CHECK(views->checkedId() == (views->button(0)->isEnabled() ? 0 : 1));
        views->button(1)->click();
        CHECK(grid->isVisible() && !graph->isVisible());
        QTest::qWait(30);
        snap("logical");
        views->button(2)->click();
        CHECK(!grid->isVisible() && graph->isVisible() && QSettings().value("cpuView").toInt() == 2);
        QTest::qWait(60);
        CHECK(graph->mapTo(&w, QPoint(0, graph->height())).y() < details->mapTo(&w, QPoint()).y());
        snap("overall");
        for (auto b : w.findChildren<QAbstractButton *>(QRegularExpression("^resource-[24]-"))) {
            b->click();
            QTest::qWait(50);
            CHECK(b->isChecked() && graph->isVisible() && !grid->isVisible() &&
                  !views->button(0)->isVisible());
            auto name = b->objectName();
            auto parts = name.split('-');
            CHECK(metrics->findData(QVariantList{parts[1].toInt(), name.section('-', 2)}) >= 0);
            CHECK(!hasDetail("用户态"));
            CHECK(!access->isVisible() && !stop->isVisible());
            if (parts[1] == "2")
                CHECK(hasDetail("读取 IOPS") && hasDetail("写入延迟"));
            if (parts[1] == "4" && details->isVisible())
                CHECK(hasDetail("渲染引擎") || hasDetail("显存频率"));
            snap(name);
        }
        auto ram = w.findChild<QAbstractButton *>("resource-1-");
        CHECK(ram);
        ram->click();
        CHECK(details->isVisible() && hasDetail("使用中") && !hasDetail("CPU 功耗"));
        auto network = w.findChild<QAbstractButton *>("resource-3-");
        CHECK(network);
        network->click();
        CHECK(hasDetail("发送") && hasDetail("接收"));
        auto cpu = w.findChild<QAbstractButton *>("resource-0-");
        CHECK(cpu);
        cpu->click();
        CHECK(graph->isVisible() && views->checkedId() == 2);
        views->button(1)->click();
    }
    QShortcut *ctrl8 = nullptr, *ctrl9 = nullptr;
    for (auto *key : w.findChildren<QShortcut *>()) {
        if (key->key() == QKeySequence("Ctrl+8"))
            ctrl8 = key;
        if (key->key() == QKeySequence("Ctrl+9"))
            ctrl9 = key;
    }
    CHECK(ctrl8 && ctrl9);
    w.navigate(0);
    CHECK(QMetaObject::invokeMethod(ctrl8, "activated"));
    QTest::qWait(25);
    CHECK(windowPackages->isVisible());
    CHECK(QMetaObject::invokeMethod(ctrl9, "activated"));
    QTest::qWait(25);
    bool shortcutSettings = false;
    for (auto *label : w.findChildren<QLabel *>())
        if (label->isVisible() && label->text().contains("Ctrl+1 至 Ctrl+9"))
            shortcutSettings = true;
    CHECK(shortcutSettings);
    struct SeenDialog {
        bool found = false;
        QString title, text, info, yesLabel;
        bool defaultCancel = false;
    };
    w.navigate(4);
    auto startupScope = w.findChild<QComboBox *>("scope");
    auto startupRecords = w.findChild<QTableWidget *>("records");
    auto startupApply = w.findChild<QPushButton *>("applyAction");
    auto startupRemove = w.findChild<QPushButton *>("removeStartup");
    CHECK(startupScope && startupRecords && startupApply && startupRemove);
    auto waitRows = [&](int count) {
        return QTest::qWaitFor([&] { return startupRecords->rowCount() == count; }, 3000);
    };
    auto uiStartupRow = [&](const QString &file) {
        for (int r = 0; r < startupRecords->rowCount(); ++r)
            if (auto *item = startupRecords->item(r, 2); item && item->text() == file)
                return r;
        return -1;
    };
    auto clickAndAnswer = [&](QPushButton *button, SeenDialog &seen, QMessageBox::StandardButton choice) {
        QTimer timer;
        int attempts = 0;
        QObject::connect(&timer, &QTimer::timeout, [&] {
            auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            if (!box) {
                if (++attempts < 200)
                    return;
                timer.stop();
                return;
            }
            seen.found = true;
            seen.title = box->windowTitle();
            seen.text = box->text();
            seen.info = box->informativeText();
            seen.defaultCancel = box->defaultButton() == box->button(QMessageBox::Cancel);
            if (auto *yes = box->button(QMessageBox::Yes))
                seen.yesLabel = yes->text();
            timer.stop();
            if (auto *b = box->button(choice))
                b->click();
            else
                box->reject();
        });
        timer.start(10);
        button->click();
        timer.stop();
    };
    CHECK(QTest::qWaitFor(
        [&] {
            return startupScope->count() == 2 && startupScope->currentText() == "个人启动项" &&
                   startupScope->itemText(1) == "系统启动项" && startupRecords->rowCount() == 2 &&
                   startupRecords->columnCount() == 5;
        },
        3000));
    CHECK(startupRecords->horizontalHeaderItem(1)->text() == "设置");
    CHECK(startupRecords->selectionMode() == QAbstractItemView::ExtendedSelection);
    CHECK(startupRemove->isVisible() && !startupRemove->isEnabled());
    CHECK(!startupApply->isEnabled());
    startupRecords->selectAll();
    CHECK(startupRecords->selectionModel()->selectedRows().size() == 2);
    CHECK(startupRemove->isEnabled() && startupRemove->text() == "删除启动项 (2)");
    CHECK(!startupApply->isEnabled() && !startupApply->toolTip().isEmpty());
    QTest::qWait(40);
    snap("startups-personal-multi");

    SeenDialog cancelDelete;
    clickAndAnswer(startupRemove, cancelDelete, QMessageBox::Cancel);
    CHECK(cancelDelete.found && cancelDelete.defaultCancel && cancelDelete.yesLabel == "永久删除");
    CHECK(cancelDelete.text.contains("永久删除选中的 2 个启动项文件") &&
          cancelDelete.text.contains("无法通过回收站恢复"));
    CHECK(cancelDelete.info.contains(uiAutostart + "/alpha.desktop") &&
          cancelDelete.info.contains(uiAutostart + "/beta.desktop"));
    CHECK(QFileInfo::exists(uiAutostart + "/alpha.desktop") &&
          QFileInfo::exists(uiAutostart + "/beta.desktop"));
    CHECK(startupRecords->rowCount() == 2);

    startupRecords->clearSelection();
    int alphaRow = uiStartupRow("alpha.desktop");
    CHECK(alphaRow >= 0);
    startupRecords->selectRow(alphaRow);
    CHECK(startupApply->isEnabled() && startupApply->text() == "启用启动项");
    CHECK(startupRemove->isEnabled() && startupRemove->text() == "删除启动项");
    SeenDialog enablePersonal;
    clickAndAnswer(startupApply, enablePersonal, QMessageBox::Yes);
    CHECK(enablePersonal.found && enablePersonal.defaultCancel && enablePersonal.title == "启用启动项");
    CHECK(enablePersonal.text.contains("个人甲") &&
          enablePersonal.info.contains(uiAutostart + "/alpha.desktop") &&
          enablePersonal.info.contains("仅修改个人启动文件"));
    CHECK(fileData(uiAutostart + "/alpha.desktop").contains("Hidden=false"));
    CHECK(QTest::qWaitFor(
        [&] {
            int r = uiStartupRow("alpha.desktop");
            return r >= 0 && startupRecords->item(r, 1)->text() == "已启用";
        },
        3000));

    startupRecords->selectAll();
    CHECK(startupRemove->isEnabled() && startupRemove->text() == "删除启动项 (2)");
    SeenDialog deletePersonal;
    clickAndAnswer(startupRemove, deletePersonal, QMessageBox::Yes);
    CHECK(deletePersonal.found && deletePersonal.defaultCancel && deletePersonal.yesLabel == "永久删除");
    CHECK(deletePersonal.info.contains(uiAutostart + "/alpha.desktop") &&
          deletePersonal.info.contains(uiAutostart + "/beta.desktop"));
    CHECK(!QFileInfo::exists(uiAutostart + "/alpha.desktop") &&
          !QFileInfo::exists(uiAutostart + "/beta.desktop"));
    CHECK(waitRows(0));
    CHECK(startupRemove->isVisible() && !startupRemove->isEnabled());

    startupScope->setCurrentIndex(1);
    CHECK(QTest::qWaitFor(
        [&] {
            return startupRecords->rowCount() == 2 && uiStartupRow("gamma.desktop") >= 0 &&
                   uiStartupRow("delta.desktop") >= 0;
        },
        3000));
    CHECK(startupRecords->selectionMode() == QAbstractItemView::SingleSelection);
    CHECK(startupRecords->horizontalHeaderItem(1)->text() == "状态");
    CHECK(!startupRemove->isVisible());
    bool systemNote = false;
    for (auto *label : w.findChildren<QLabel *>())
        if (label->isVisible() && label->text().contains("系统启动项原件只读，不能删除"))
            systemNote = true;
    CHECK(systemNote);
    int gammaRow = uiStartupRow("gamma.desktop"), deltaRow = uiStartupRow("delta.desktop");
    CHECK(startupRecords->item(gammaRow, 1)->text() == "已启用");
    CHECK(startupRecords->item(deltaRow, 1)->text() == "已禁用（系统）");
    CHECK(!startupApply->isEnabled());
    startupRecords->selectRow(gammaRow);
    CHECK(startupApply->isEnabled() && startupApply->text() == "禁用启动项");
    SeenDialog disableSystem;
    clickAndAnswer(startupApply, disableSystem, QMessageBox::Yes);
    CHECK(disableSystem.found && disableSystem.defaultCancel && disableSystem.title == "禁用启动项");
    CHECK(disableSystem.text.contains("系统丙") && disableSystem.info.contains("不会修改系统原件") &&
          disableSystem.info.contains(uiAutostart + "/gamma.desktop"));
    CHECK(QTest::qWaitFor(
        [&] {
            int r = uiStartupRow("gamma.desktop");
            return r >= 0 && startupRecords->item(r, 1)->text() == "已禁用（个人覆盖）";
        },
        3000));
    CHECK(fileData(uiSystemAutostart + "/gamma.desktop").contains("Hidden=false"));
    CHECK(fileData(uiAutostart + "/gamma.desktop").contains("Hidden=true"));

    gammaRow = uiStartupRow("gamma.desktop");
    startupRecords->selectRow(gammaRow);
    CHECK(startupApply->isEnabled() && startupApply->text() == "启用启动项");
    SeenDialog enableSystem;
    clickAndAnswer(startupApply, enableSystem, QMessageBox::Yes);
    CHECK(enableSystem.found && enableSystem.defaultCancel && enableSystem.title == "启用启动项");
    CHECK(enableSystem.info.contains("不会修改系统原件") &&
          enableSystem.info.contains(uiAutostart + "/gamma.desktop"));
    CHECK(QTest::qWaitFor(
        [&] {
            int r = uiStartupRow("gamma.desktop");
            return r >= 0 && startupRecords->item(r, 1)->text() == "已启用（个人覆盖）";
        },
        3000));
    CHECK(fileData(uiSystemAutostart + "/gamma.desktop").contains("Hidden=false"));
    CHECK(fileData(uiAutostart + "/gamma.desktop").contains("Hidden=false"));
    deltaRow = uiStartupRow("delta.desktop");
    startupRecords->selectRow(deltaRow);
    CHECK(startupApply->isEnabled() && startupApply->text() == "启用启动项");
    CHECK(!startupRemove->isVisible());
    QTest::qWait(40);
    snap("startups-system");

    startupScope->setCurrentIndex(0);
    CHECK(QTest::qWaitFor(
        [&] { return startupRecords->rowCount() == 1 && uiStartupRow("gamma.desktop") >= 0; }, 3000));
    CHECK(startupRecords->selectionMode() == QAbstractItemView::ExtendedSelection);
    CHECK(startupRemove->isVisible() && !startupRemove->isEnabled());
    CHECK(startupRecords->item(uiStartupRow("gamma.desktop"), 0)->text() == "系统丙");
    startupScope->setCurrentIndex(1);
    CHECK(QTest::qWaitFor(
        [&] {
            int r = uiStartupRow("gamma.desktop");
            return startupRecords->rowCount() == 2 && r >= 0 &&
                   startupRecords->item(r, 1)->text() == "已启用（个人覆盖）";
        },
        3000));

    {
        Packages page;
        int loads = 0, searches = 0;
        QString mode = "quick";
        QStringList wrapped;
        page.loader = [&loads] {
            ++loads;
            PackageSnapshot s;
            s.installed = {{"zlib", "1:1.3.1-2", false}, {"yay", "13.1.0-1", true}};
            s.updates = {{"mesa", "25.0-1", "25.0.2-1", false}, {"yay", "13.1.0-1", "13.2.0-1", true}};
            return s;
        };
        page.searchLoader = [&searches](const QString &query) {
            ++searches;
            SearchResponse r;
            if (query == "none")
                return r;
            r.items = {{"pacman", "7.1.0-1", "core", "Package manager", true, false},
                       {"yay", "13.1.0-1", "aur", "AUR helper", false, true}};
            return r;
        };
        page.commandWrap = [&](const QStringList &command) {
            wrapped << command.join(' ');
            if (mode == "interactive")
                return QStringList{"sh", "-c",
                                   "printf 'ready\\n'; read answer; printf 'answer:%s\\n' \"$answer\""};
            return QStringList{"sh", "-c", "printf 'stub-ok\\n'"};
        };
        page.resize(900, 620);
        page.show();
        QTest::qWait(30);
        auto tabs = page.findChild<QButtonGroup *>("packageTabs");
        auto refresh = page.findChild<QPushButton *>("packageRefresh");
        auto searchInput = page.findChild<QLineEdit *>("packageSearchInput");
        auto searchButton = page.findChild<QPushButton *>("packageSearchButton");
        auto install = page.findChild<QPushButton *>("packageInstall");
        auto upgrade = page.findChild<QPushButton *>("packageUpgrade");
        auto uninstall = page.findChild<QPushButton *>("packageUninstall");
        auto upgradeSystemButton = page.findChild<QPushButton *>("packageUpgradeSystem");
        auto upgradeAurButton = page.findChild<QPushButton *>("packageUpgradeAur");
        auto refreshDbButton = page.findChild<QPushButton *>("packageRefreshDb");
        auto cleanCacheButton = page.findChild<QPushButton *>("packageCleanCache");
        auto interruptButton = page.findChild<QPushButton *>("terminalInterrupt");
        auto table = page.findChild<QTableWidget *>("packageTable");
        auto status = page.findChild<QLabel *>("packageStatus");
        auto terminalStatus = page.findChild<QLabel *>("terminalStatus");
        auto terminal = static_cast<TerminalWidget *>(page.findChild<QWidget *>("packageTerminal"));
        CHECK(tabs && tabs->buttons().size() == 3 && tabs->button(0)->text() == "已安装" &&
              tabs->button(1)->text() == "可更新" && tabs->button(2)->text() == "搜索安装");
        CHECK(refresh && searchInput && searchButton && install && upgrade && uninstall &&
              upgradeSystemButton && upgradeAurButton && refreshDbButton && cleanCacheButton &&
              interruptButton && table && status && terminalStatus && terminal);
        CHECK(loads == 0 && table->rowCount() == 0 && table->columnCount() == 3);
        CHECK(status->text().contains("点击「刷新列表」") && terminalStatus->text() == "尚未运行命令");
        CHECK(uninstall->isVisible() && !uninstall->isEnabled() && !upgrade->isVisible() &&
              !install->isVisible() && !searchInput->isVisible() && !interruptButton->isEnabled());

        refresh->click();
        CHECK(QTest::qWaitFor([&] { return loads == 1 && table->rowCount() == 2 && refresh->isEnabled(); },
                              3000));
        CHECK(status->text().contains("已安装 2 个包") && status->text().contains("AUR 1 个"));
        CHECK(table->item(0, 0)->text() == "zlib" && table->item(0, 2)->text() == "官方仓库");
        CHECK(table->item(1, 0)->text() == "yay" && table->item(1, 2)->text() == "AUR");
        auto sourceFilter = page.findChild<QComboBox *>("packageSourceFilter");
        CHECK(sourceFilter && sourceFilter->count() == 3 && sourceFilter->itemText(0) == "全部来源" &&
              sourceFilter->itemText(1) == "官方仓库" && sourceFilter->itemText(2) == "AUR" &&
              sourceFilter->currentIndex() == 0);
        sourceFilter->setCurrentIndex(1);
        CHECK(table->rowCount() == 1 && table->item(0, 0)->text() == "zlib");
        CHECK(status->text().contains("来源分类：官方仓库（1/2）"));
        sourceFilter->setCurrentIndex(2);
        CHECK(table->rowCount() == 1 && table->item(0, 0)->text() == "yay");
        CHECK(status->text().contains("来源分类：AUR（1/2）"));
        sourceFilter->setCurrentIndex(0);
        CHECK(table->rowCount() == 2 && !status->text().contains("来源分类"));
        table->selectRow(0);
        CHECK(uninstall->isEnabled());
        SeenDialog removeCancel;
        clickAndAnswer(uninstall, removeCancel, QMessageBox::Cancel);
        CHECK(removeCancel.found && removeCancel.defaultCancel && removeCancel.title == "卸载选中包" &&
              removeCancel.yesLabel == "卸载" && removeCancel.text.contains("yay -Rns zlib") &&
              removeCancel.info.contains("内嵌 PTY 终端"));
        CHECK(wrapped.isEmpty() && !terminal->running());
        SeenDialog removeYes;
        clickAndAnswer(uninstall, removeYes, QMessageBox::Yes);
        CHECK(wrapped.size() == 1 && wrapped[0] == "yay -Rns zlib");
        CHECK(QTest::qWaitFor([&] { return loads >= 2 && !terminal->running() && refresh->isEnabled(); },
                              4000));
        CHECK(terminalStatus->text().contains("退出码 0") && terminal->screenText().contains("stub-ok"));

        tabs->button(1)->click();
        CHECK(tabs->button(1)->isChecked() && !uninstall->isVisible() && upgrade->isVisible() &&
              !install->isVisible() && !searchInput->isVisible());
        CHECK(table->rowCount() == 2 && table->columnCount() == 4 &&
              table->horizontalHeaderItem(2)->text() == "新版本" && table->item(0, 2)->text() == "25.0.2-1");
        CHECK(!upgrade->isEnabled());
        sourceFilter->setCurrentIndex(2);
        CHECK(table->rowCount() == 1 && table->item(0, 0)->text() == "yay");
        CHECK(status->text().contains("来源分类：AUR（1/2）"));
        sourceFilter->setCurrentIndex(0);
        CHECK(table->rowCount() == 2);
        table->selectRow(0);
        CHECK(upgrade->isEnabled());
        SeenDialog upgradeCancel;
        clickAndAnswer(upgrade, upgradeCancel, QMessageBox::Cancel);
        CHECK(upgradeCancel.found && upgradeCancel.defaultCancel && upgradeCancel.title == "升级选中包" &&
              upgradeCancel.yesLabel == "升级" && upgradeCancel.text.contains("yay -S mesa"));
        CHECK(wrapped.size() == 1);
        SeenDialog upgradeYes;
        clickAndAnswer(upgrade, upgradeYes, QMessageBox::Yes);
        CHECK(wrapped.size() == 2 && wrapped[1] == "yay -S mesa");
        CHECK(QTest::qWaitFor([&] { return loads >= 3 && !terminal->running() && refresh->isEnabled(); },
                              4000));

        tabs->button(2)->click();
        CHECK(searchInput->isVisible() && searchButton->isVisible() && install->isVisible() &&
              !upgrade->isVisible() && !uninstall->isVisible() && !searchButton->isEnabled());
        searchButton->click();
        QTest::qWait(30);
        CHECK(searches == 0);
        searchInput->setText("pac");
        CHECK(searchButton->isEnabled());
        searchButton->click();
        CHECK(QTest::qWaitFor(
            [&] { return searches == 1 && table->rowCount() == 2 && searchButton->isEnabled(); }, 3000));
        CHECK(status->text().contains("找到 2 个结果"));
        CHECK(table->columnCount() == 5 && table->horizontalHeaderItem(2)->text() == "来源");
        CHECK(table->item(0, 2)->text() == "官方仓库 · core" && table->item(1, 2)->text() == "AUR");
        CHECK(table->item(0, 3)->text() == "已安装" && table->item(1, 3)->text() == "—");
        CHECK(table->item(0, 4)->text() == "Package manager" && table->item(1, 4)->text() == "AUR helper");
        searchInput->setText("none");
        searchButton->click();
        CHECK(QTest::qWaitFor(
            [&] { return searches == 2 && table->rowCount() == 0 && searchButton->isEnabled(); }, 3000));
        CHECK(status->text().contains("没有找到匹配「none」的包（已搜索官方仓库和 AUR）"));
        searchInput->setText("pac");
        searchButton->click();
        CHECK(QTest::qWaitFor(
            [&] { return searches == 3 && table->rowCount() == 2 && searchButton->isEnabled(); }, 3000));
        sourceFilter->setCurrentIndex(1);
        CHECK(table->rowCount() == 1 && table->item(0, 0)->text() == "pacman");
        CHECK(status->text().contains("来源分类：官方仓库（1/2）"));
        sourceFilter->setCurrentIndex(2);
        CHECK(table->rowCount() == 1 && table->item(0, 0)->text() == "yay");
        CHECK(status->text().contains("来源分类：AUR（1/2）"));
        sourceFilter->setCurrentIndex(0);
        CHECK(table->rowCount() == 2);
        table->selectRow(1);
        CHECK(install->isEnabled());
        SeenDialog installCancel;
        clickAndAnswer(install, installCancel, QMessageBox::Cancel);
        CHECK(installCancel.found && installCancel.defaultCancel && installCancel.title == "安装选中包" &&
              installCancel.yesLabel == "安装" && installCancel.text.contains("yay -S yay") &&
              installCancel.text.contains("PKGBUILD") && installCancel.info.contains("内嵌 PTY 终端"));
        CHECK(wrapped.size() == 2);
        SeenDialog installYes;
        clickAndAnswer(install, installYes, QMessageBox::Yes);
        CHECK(wrapped.size() == 3 && wrapped[2] == "yay -S yay");
        CHECK(QTest::qWaitFor([&] { return loads >= 4 && !terminal->running() && refresh->isEnabled(); },
                              4000));

        SeenDialog aurCancel;
        clickAndAnswer(upgradeAurButton, aurCancel, QMessageBox::Cancel);
        CHECK(aurCancel.found && aurCancel.defaultCancel && aurCancel.title == "仅升级 AUR" &&
              aurCancel.yesLabel == "升级" && aurCancel.text.contains("yay -Sua"));
        SeenDialog dbCancel;
        clickAndAnswer(refreshDbButton, dbCancel, QMessageBox::Cancel);
        CHECK(dbCancel.found && dbCancel.defaultCancel && dbCancel.title == "刷新包数据库" &&
              dbCancel.yesLabel == "刷新" && dbCancel.text.contains("yay -Sy"));
        SeenDialog cleanCancel;
        clickAndAnswer(cleanCacheButton, cleanCancel, QMessageBox::Cancel);
        CHECK(cleanCancel.found && cleanCancel.defaultCancel && cleanCancel.title == "清理 yay 缓存" &&
              cleanCancel.yesLabel == "清理" && cleanCancel.text.contains("yay -Sc"));
        CHECK(wrapped.size() == 3);

        mode = "interactive";
        SeenDialog systemSeen;
        clickAndAnswer(upgradeSystemButton, systemSeen, QMessageBox::Yes);
        CHECK(systemSeen.found && systemSeen.defaultCancel && systemSeen.title == "系统完整升级" &&
              systemSeen.yesLabel == "升级" && systemSeen.text.contains("yay -Syu"));
        CHECK(wrapped.size() == 4 && wrapped[3] == "yay -Syu");
        CHECK(QTest::qWaitFor([&] { return terminal->running() && terminal->screenText().contains("ready"); },
                              3000));
        CHECK(terminalStatus->text() == "运行中" && interruptButton->isEnabled());
        CHECK(!upgradeSystemButton->isEnabled() && !upgradeAurButton->isEnabled() &&
              !refreshDbButton->isEnabled() && !cleanCacheButton->isEnabled());
        QTest::keyClicks(terminal, "ok");
        QTest::keyClick(terminal, Qt::Key_Return);
        CHECK(QTest::qWaitFor([&] { return loads >= 5 && !terminal->running() && refresh->isEnabled(); },
                              4000));
        CHECK(terminal->screenText().contains("answer:ok") && terminalStatus->text().contains("退出码 0"));
        CHECK(upgradeSystemButton->isEnabled() && upgradeAurButton->isEnabled() &&
              refreshDbButton->isEnabled() && cleanCacheButton->isEnabled() && !interruptButton->isEnabled());

        SeenDialog interruptSeen;
        clickAndAnswer(upgradeSystemButton, interruptSeen, QMessageBox::Yes);
        CHECK(wrapped.size() == 5 && wrapped[4] == "yay -Syu");
        CHECK(QTest::qWaitFor([&] { return terminal->running() && terminal->screenText().contains("ready"); },
                              3000));
        interruptButton->click();
        CHECK(QTest::qWaitFor([&] { return loads >= 6 && !terminal->running() && refresh->isEnabled(); },
                              4000));
        CHECK(terminalStatus->text().contains("信号") && !interruptButton->isEnabled());
        CHECK(upgradeSystemButton->isEnabled() && refreshDbButton->isEnabled());
        page.close();
    }

    ui::applyTheme(2);
    w.resize(980, 655);
    w.navigate(4);
    QTest::qWait(150);
    snap("dark-startups");
    w.navigate(7);
    QTest::qWait(80);
    snap("dark-yay");
    w.navigate(1);
    QTest::qWait(80);
    snap("dark-logical");
    for (auto b : w.findChildren<QAbstractButton *>(QRegularExpression("^resource-[24]-"))) {
        b->click();
        QTest::qWait(50);
        CHECK(w.width() <= 980 && w.height() <= 655);
        snap("dark-" + b->objectName());
    }
    w.navigate(0);
    QTest::qWait(60);
    snap("dark");
    CHECK(processCard->isVisible());
    pageRect = QRect(processes->mapTo(&w, QPoint()), processes->size());
    cardRect = QRect(processCard->mapTo(&w, QPoint()), processCard->size());
    CHECK(pageRect.contains(cardRect));
    detailButton->click();
    CHECK(cardMore->isVisible());
    QTest::qWait(40);
    snap("dark-card-expanded");
    cardRect = QRect(processCard->mapTo(&w, QPoint()), processCard->size());
    CHECK(pageRect.contains(cardRect));
    CHECK(tasks->columnWidth(0) >= 150);
    w.close();
    QThreadPool::globalInstance()->waitForDone();
    qInfo() << "All checks passed";
    return 0;
}
