#include "window.h"
#include "graphics.h"
#include <QTest>
#include <sched.h>
#include <unistd.h>

#define CHECK(x)                                                                                             \
    do {                                                                                                     \
        if (!(x)) {                                                                                          \
            qCritical() << "FAIL" << __LINE__ << #x;                                                         \
            return 1;                                                                                        \
        }                                                                                                    \
    } while (false)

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
    CHECK(h.ready() && h.hasLegacyGpu() && h.save(s));
    auto legacyGpu = h.range(0, 4);
    CHECK(legacyGpu.size() == 1 && legacyGpu.first().value == 10);
    CHECK(h.range(0, 2).size() == 2 && h.range(0, 2).last().value == 100);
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
    CHECK(!h.hasLegacyGpu());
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

int main(int argc, char **argv) {
    QTemporaryDir dir;
    CHECK(dir.isValid());
    qputenv("XDG_DATA_HOME", dir.path().toUtf8());
    qputenv("XDG_CONFIG_HOME", dir.path().toUtf8());
    QApplication app(argc, argv);
    app.setOrganizationName("xmn-tests");
    app.setApplicationName("xmn-monitor-tests");
    app.setStyle("Fusion");
    app.setWindowIcon(QIcon(":/xmn-monitor.svg"));
    QFont f({"Noto Sans", "Noto Sans CJK SC", "sans-serif"});
    f.setPixelSize(13);
    app.setFont(f);
    CHECK(!app.windowIcon().pixmap(32).isNull());
    CHECK(backend(dir.path()) == 0);
    QSettings().setValue("interval", 500);
    QSettings().setValue("theme", 1);
    Window w;
    if (app.platformName() == "wayland")
        w.setAttribute(Qt::WA_DontShowOnScreen);
    w.show();
    CHECK(QTest::qWaitFor([&] { return w.hasData(); }, 5000));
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
    for (int i = 1; i <= 7; ++i) {
        w.navigate(i);
        QTest::qWait(140);
        snap(QString::number(i));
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
    ui::applyTheme(2);
    w.resize(980, 655);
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
    CHECK(tasks->columnWidth(0) >= 150);
    w.close();
    QThreadPool::globalInstance()->waitForDone();
    qInfo() << "All checks passed";
    return 0;
}
