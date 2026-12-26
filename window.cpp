#include "window.h"
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QtConcurrent>

namespace {
const QStringList titles = {"进程",     "性能",     "历史记录", "服务", "启动项",
                            "网络连接", "文件占用", "yay 管理", "设置"};
const QStringList symbols = {"list", "activity", "history", "service", "power",
                             "link", "folder",   "package", "settings"};
const QStringList descriptions = {
    "当前会话下的服务可启动或停止，系统服务仅供查看。",
    "个人自动启动目录中的常规桌面文件。可多选永久删除个人启动文件，更改将在下次登录时生效。",
    "本机 TCP / UDP 套接字。进程归属受系统权限限制。",
    "将文件或目录拖入窗口，查找当前用户持有的文件描述符。"};
const QString startupSystemNote =
    "系统启动项原件只读，不能删除。启用或禁用会在个人目录创建或更新 Hidden 覆盖，下次登录生效。";
QString startupFolder() {
    return QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + "/autostart";
}
QFrame *panel() {
    auto f = new QFrame;
    f->setObjectName("panel");
    return f;
}
QString freq(double v) {
    return v < 0 ? "—" : QString::number(v / 1000., 'f', 2) + " GHz";
}
QString degree(double v) {
    return v < 0 ? "—" : QString::number(v, 'f', 0) + " °C";
}
QString quantity(double v, int digits = 0, const QString &unit = {}) {
    return v < 0 ? "—" : QString::number(v, 'f', digits) + unit;
}
QList<Reading> diskSpecs(const Disk &d) {
    const QString space =
        "汇总直接挂载的文件系统，排除未挂载分区、交换分区和重复挂载。可用空间不含系统预留。";
    QList<Reading> data{{"容量", sizeText(d.size)},
                        {"类型", d.type.isEmpty() ? "—" : d.type},
                        {"物理扇区", sizeText(d.sector)}};
    if (d.mounted > 0) {
        data.append({"挂载容量", sizeText(d.mounted), space});
        data.append({"已用空间", sizeText(d.used), space});
        data.append({"可用空间", sizeText(d.available), space});
        data.append({"空间使用率", percent(100. * d.used / d.mounted), space});
    }
    data.append({"累计读取", sizeText(d.readBytes), "从本次设备上线开始累计"});
    data.append({"累计写入", sizeText(d.writeBytes), "从本次设备上线开始累计"});
    return data;
}
} // namespace

Window::Window() : history(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)) {
    setWindowTitle(QGuiApplication::applicationDisplayName());
    setAcceptDrops(true);
    resize(1260, 810);
    setMinimumSize(970, 650);
    interval = settings.value("interval", 1000).toInt();
    if (!QList<int>{500, 1000, 2000, 5000}.contains(interval))
        interval = 1000;
    record = settings.value("record", true).toBool() && history.ready();
    ui::applyTheme(settings.value("theme", 0).toInt());
    shell();
    initTray();
    auto saved = settings.value("geometry").toByteArray();
    if (!saved.isEmpty())
        restoreGeometry(saved);
    timer.setInterval(interval);
    connect(&timer, &QTimer::timeout, this, &Window::sample);
    connect(&poll, &QFutureWatcher<Sample>::finished, this, [this] {
        if (!paused && !reset)
            render(poll.result());
    });
    flash.setSingleShot(true);
    connect(&flash, &QTimer::timeout, flashText, &QLabel::clear);
    connect(qApp->styleHints(), &QStyleHints::colorSchemeChanged, this, [this] {
        if (!settings.value("theme", 0).toInt())
            ui::applyTheme(0);
    });
    navigate(0);
    sample();
    timer.start();
    QTimer::singleShot(350, this, &Window::sample);
}
void Window::shell() {
    auto root = new QWidget;
    root->setObjectName("root");
    setCentralWidget(root);
    auto all = ui::row(root, 0);
    auto side = new QFrame;
    side->setObjectName("side");
    side->setFixedWidth(176);
    all->addWidget(side);
    auto left = ui::column(side, 5);
    left->setContentsMargins(13, 21, 13, 15);
    auto brand = ui::row();
    brand->setContentsMargins(9, 0, 0, 18);
    auto logo = ui::label("");
    logo->setPixmap(windowIcon().pixmap(36));
    brand->addWidget(logo);
    brand->addWidget(ui::label("Nya", "brand"));
    brand->addStretch();
    left->addLayout(brand);
    for (int i = 0; i < titles.size(); ++i) {
        if (i == 0 || i == 3) {
            auto l = ui::label(i == 0 ? "监控" : "管理", "small");
            l->setContentsMargins(14, i == 0 ? 3 : 17, 0, 3);
            left->addWidget(l);
        }
        if (i == 8)
            left->addStretch();
        auto b = ui::button("   " + titles[i], symbols[i], "nav");
        b->setCheckable(true);
        b->setIconSize({19, 19});
        b->setProperty("section", i);
        connect(b, &QPushButton::clicked, this, [this, i] { navigate(i); });
        left->addWidget(b);
        nav << b;
        auto key = new QShortcut(QKeySequence("Ctrl+" + QString::number(i + 1)), this);
        connect(key, &QShortcut::activated, b, &QPushButton::click);
    }
    body = ui::column(nullptr, 15);
    body->setContentsMargins(22, 20, 22, 12);
    all->addLayout(body, 1);
    auto header = ui::row(nullptr, 10);
    header->setContentsMargins(0, 0, 0, 3);
    body->addLayout(header);
    title = ui::label("", "title");
    count = ui::label("", "badge");
    header->addWidget(title);
    header->addWidget(count);
    header->addStretch();
    search = new QLineEdit;
    search->setObjectName("search");
    search->setClearButtonEnabled(true);
    search->addAction(ui::icon("search"), QLineEdit::LeadingPosition);
    search->setMinimumWidth(245);
    search->setMaximumWidth(340);
    run = ui::button("运行新任务", "plus", "primary");
    pause = ui::button("", "pause");
    pause->setToolTip("暂停采样  ·  空格");
    pause->setObjectName("pause");
    reload = ui::button("刷新", "refresh");
    header->addWidget(search);
    header->addWidget(run);
    header->addWidget(reload);
    header->addWidget(pause);
    connect(run, &QPushButton::clicked, this, &Window::newTask);
    connect(pause, &QPushButton::clicked, this, [this] {
        paused = !paused;
        pause->setProperty("symbol", paused ? "play" : "pause");
        pause->setIcon(ui::icon(paused ? "play" : "pause"));
        pause->setToolTip(paused ? "恢复采样  ·  空格" : "暂停采样  ·  空格");
        if (paused) {
            timer.stop();
            if (power.running())
                power.stop();
        } else {
            reset = true;
            sample();
            timer.start();
            QTimer::singleShot(350, this, &Window::sample);
        }
        liveStatus();
    });
    connect(reload, &QPushButton::clicked, this, &Window::populateRecords);
    connect(search, &QLineEdit::textChanged, this, &Window::filter);
    connect(new QShortcut(QKeySequence::Find, this), &QShortcut::activated, this, [this] {
        if (search->isVisible()) {
            search->setFocus();
            search->selectAll();
        }
    });
    connect(new QShortcut(QKeySequence("Ctrl+N"), this), &QShortcut::activated, this, &Window::newTask);
    connect(new QShortcut(QKeySequence("Space"), this), &QShortcut::activated, this, [this] {
        if (page < 3 && !search->hasFocus())
            pause->click();
    });
    tiles = new QScrollArea;
    tiles->setWidgetResizable(true);
    tiles->setFrameShape(QFrame::NoFrame);
    tiles->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    tiles->setStyleSheet("QScrollArea, QScrollArea > QWidget > QWidget {background:transparent;}");
    tiles->setFixedHeight(108);
    auto ribbon = new QWidget;
    strip = ui::row(ribbon, 8);
    strip->setSizeConstraint(QLayout::SetMinAndMaxSize);
    tiles->setWidget(ribbon);
    connect(tiles->horizontalScrollBar(), &QScrollBar::rangeChanged, this, [this](int lo, int hi) {
        if (page != 1)
            tiles->setFixedHeight(108 + (hi > lo ? tiles->horizontalScrollBar()->sizeHint().height() : 0));
    });
    body->addWidget(tiles);
    pages = new QStackedWidget;
    body->addWidget(pages, 1);
    processes = new Processes;
    processes->refresh = [this] { QTimer::singleShot(150, this, &Window::sample); };
    processes->notify = [this](QString text) { notify(text); };
    processes->locateAction = [this] { locateProcess(); };
    pages->addWidget(processes);
    pages->addWidget(performance());
    header->insertWidget(header->count() - 1, stopPower);
    header->insertWidget(header->count() - 1, cpuMode);
    pages->addWidget(archive());
    pages->addWidget(utilities());
    pages->addWidget(preferences());
    packages = new Packages;
    pages->addWidget(packages);
    syncCards();
    auto bottom = ui::row(nullptr, 14);
    status = ui::label("", "small");
    footer = ui::label("", "small");
    now = ui::label("", "small");
    flashText = ui::label("", "small");
    bottom->addWidget(status);
    bottom->addWidget(footer);
    bottom->addStretch();
    bottom->addWidget(flashText);
    bottom->addWidget(now);
    body->addLayout(bottom);
    liveStatus();
}
void Window::liveStatus() {
    status->setText(paused ? "●  已暂停" : QString("●  实时  ·  %1 秒").arg(interval / 1000.));
    status->setStyleSheet("color:" + (paused ? ui::tint(2) : ui::tint(3)).name());
}
void Window::notify(QString message) {
    flashText->setText(message);
    flash.start(5000);
}
void Window::navigate(int i) {
    if (i < 0 || i >= titles.size())
        return;
    ++request;
    const bool wasPerformance = page == 1;
    page = i;
    if (wasPerformance != (i == 1))
        moveCards(i == 1);
    for (int j = 0; j < nav.size(); ++j) {
        nav[j]->setChecked(j == i);
        nav[j]->setIcon(ui::icon(symbols[j], i == j ? ui::tint() : ui::muted(), 19));
    }
    title->setText(titles[i]);
    count->setVisible(i == 0);
    pause->setVisible(i < 3);
    cpuMode->setVisible(i == 1 && active->resource.metric == 0);
    stopPower->setVisible(i == 1 && active->resource.metric == 0 && power.running());
    tiles->setVisible(i < 2);
    for (auto card : std::as_const(cards))
        card->setChecked(i == 1 && card == active);
    run->setVisible(i == 0);
    bool tool = i >= 3 && i <= 6;
    search->setVisible(i == 0 || tool);
    reload->setVisible(tool);
    search->clear();
    search->setPlaceholderText(i == 0   ? "搜索进程、PID 或用户     Ctrl+F"
                               : i == 5 ? "搜索地址、端口或进程"
                                        : "筛选当前列表     Ctrl+F");
    pages->setCurrentIndex(tool ? 3 : i == 8 ? 4 : i == 7 ? 5 : i);
    if (i == 0)
        processes->accept(latest);
    if (i == 1)
        showPerformance();
    if (i == 2) {
        historyChoices();
        showHistory();
    }
    if (tool) {
        if (i == 3 || i == 4) {
            QSignalBlocker lock(scope);
            scope->clear();
            scope->addItems(i == 3 ? QStringList{"我的服务", "系统服务"}
                                   : QStringList{"个人启动项", "系统启动项"});
            scope->setCurrentIndex(0);
            records->setSelectionMode(i == 4 ? QAbstractItemView::ExtendedSelection
                                             : QAbstractItemView::SingleSelection);
        }
        toolNote->setText(i == 4 ? descriptions[1] : descriptions[i - 3]);
        scope->setVisible(i == 3 || i == 4);
        filePath->setVisible(i == 6);
        browse->setVisible(i == 6);
        folder->setVisible(i == 6);
        apply->setVisible(i == 3 || i == 4);
        removeStartupButton->setVisible(false);
        records->clear();
        records->setRowCount(0);
        records->setColumnCount(0);
        populateRecords();
    }
}

void Window::moveCards(bool sidebar) {
    tiles->hide();
    body->removeWidget(tiles);
    performanceRow->removeWidget(tiles);
    strip->setDirection(sidebar ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
    strip->setAlignment(sidebar ? Qt::AlignTop : Qt::Alignment{});
    strip->setSpacing(sidebar ? 3 : 8);
    for (auto card : std::as_const(cards))
        card->setSidebar(sidebar);
    tiles->setVerticalScrollBarPolicy(sidebar ? Qt::ScrollBarAsNeeded : Qt::ScrollBarAlwaysOff);
    tiles->setHorizontalScrollBarPolicy(sidebar ? Qt::ScrollBarAlwaysOff : Qt::ScrollBarAsNeeded);
    if (sidebar) {
        tiles->setMinimumSize(158, 0);
        tiles->setMaximumSize(198, QWIDGETSIZE_MAX);
        performanceRow->insertWidget(0, tiles, 19);
    } else {
        tiles->setMinimumSize(0, 108);
        tiles->setMaximumSize(QWIDGETSIZE_MAX, 108);
        body->insertWidget(1, tiles);
    }
    strip->activate();
}

void Window::togglePower() {
    if (power.running()) {
        power.stop();
        return;
    }
    if (paused) {
        notify("请先恢复采样");
        return;
    }
    power.start();
    showPerformance();
}
void Window::sample() {
    if (paused || poll.isRunning())
        return;
    bool fresh = std::exchange(reset, false);
    poll.setFuture(QtConcurrent::run([c = collector, fresh] {
        if (fresh)
            c->reset();
        return c->sample();
    }));
}
void Window::render(Sample s) {
    if (s.cpu < 0 && latest.cpu >= 0)
        return;
    latest = std::move(s);
    auto &cur = latest;
    count->setText(QString::number(cur.tasks.size()));
    footer->setText(
        QString("%1 个线程     ·     运行时间 %2").arg(cur.threads).arg(durationText(cur.uptime)));
    now->setText(ui::clock(cur.time));
    syncCards();
    for (auto card : std::as_const(cards))
        card->append(cur);
    cores->append(cur);
    if (record && !history.save(cur))
        notify("无法写入本地历史记录");
    if (page == 0)
        processes->accept(cur);
    else if (page == 1)
        showPerformance();
    else if (page == 2)
        showHistory();
    if (tray)
        tray->setToolTip("Nyamonitor   CPU " + percent(cur.cpu) + "   内存 " + percent(cur.memory()));
}

void Window::syncCards() {
    QList<Resource> items{{0, {}, "CPU", {}}, {1, {}, "内存", {}}};
    for (const auto &disk : std::as_const(latest.disks))
        items.append({2, disk.name, disk.name, "磁盘  " + disk.name + "  ·  " + disk.model});
    items.append({3, {}, "网络", {}});
    QHash<QString, int> counts, numbers;
    for (const auto &gpu : std::as_const(latest.gpus))
        ++counts[gpu.kind];
    for (const auto &gpu : std::as_const(latest.gpus)) {
        QString label = gpu.kind;
        if (counts[gpu.kind] > 1)
            label += " " + QString::number(++numbers[gpu.kind]);
        items.append({4, gpu.id, label, label + "  ·  " + gpu.name + "  ·  " + gpu.id});
    }
    if (std::equal(cards.cbegin(), cards.cend(), items.cbegin(), items.cend(),
                   [](Tile *card, const Resource &item) { return card->resource == item; }))
        return;

    // A hotplug or driver reorder must not transfer another device's graph to an existing card.
    auto old = std::exchange(cards, {});
    for (const auto &item : std::as_const(items)) {
        auto it = std::find_if(old.begin(), old.end(), [&](Tile *c) { return c->resource == item; });
        Tile *card;
        if (it != old.end()) {
            card = *it;
            old.erase(it);
            strip->removeWidget(card);
        } else {
            card = new Tile(item);
            card->setSidebar(page == 1);
            card->setObjectName(QString("resource-%1-%2").arg(item.metric).arg(item.id));
            connect(card, &Tile::clicked, this, [this, card] {
                active = card;
                navigate(1);
                tiles->ensureWidgetVisible(card, 4, 0);
            });
        }
        cards.append(card);
        strip->addWidget(card, 1);
    }
    if (!cards.contains(active))
        active = cards.first();
    qDeleteAll(old);
    active->setChecked(page == 1);
    historyChoices();
}

QWidget *Window::performance() {
    auto pageWidget = new QWidget;
    performanceRow = ui::row(pageWidget, 12);
    auto box = panel();
    performanceRow->addWidget(box, 81);
    auto layout = ui::column(box, 10);
    layout->setContentsMargins(16, 12, 16, 14);
    auto heading = ui::row();
    resourceTitle = ui::label({}, "resourceTitle");
    heading->addWidget(resourceTitle);
    device = ui::label("", "deviceName");
    device->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    device->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    heading->addWidget(device, 1);
    cpuMode = new QFrame;
    cpuMode->setObjectName("segment");
    auto modes = ui::row(cpuMode, 2);
    modes->setContentsMargins(2, 2, 2, 2);
    cpuButtons = new QButtonGroup(this);
    cpuButtons->setObjectName("cpuViews");
    const QStringList views{"按核心", "逻辑 CPU", "整体"};
    int saved = qBound(0, settings.value("cpuView", 0).toInt(), 2);
    for (int i = 0; i < views.size(); ++i) {
        auto b = ui::button(views[i], {}, "tab");
        b->setCheckable(true);
        b->setChecked(i == saved);
        cpuButtons->addButton(b, i);
        modes->addWidget(b);
    }
    connect(cpuButtons, &QButtonGroup::idClicked, this, [this](int mode) {
        settings.setValue("cpuView", mode);
        showPerformance();
        coreBox->verticalScrollBar()->setValue(0);
    });
    layout->addLayout(heading);
    graph = new Chart;
    graph->setObjectName("liveChart");
    layout->addWidget(graph, 1);
    cores = new CoreGrid;
    cores->setObjectName("coreGrid");
    coreBox = new QScrollArea;
    coreBox->setWidgetResizable(true);
    coreBox->setWidget(cores);
    coreBox->setFrameShape(QFrame::NoFrame);
    coreBox->setStyleSheet("QScrollArea, QScrollArea > QWidget > QWidget {background:transparent;}");
    layout->addWidget(coreBox, 1);
    details = new DetailGrid;
    layout->addWidget(details);
    stopPower = ui::button("停止读取功耗");
    stopPower->setObjectName("stopPower");
    details->powerButton->setToolTip(
        "系统将请求授权，仅本次运行使用 perf 读取 CPU 封装能耗。不会更改系统权限。");
    connect(details->powerButton, &QPushButton::clicked, this, &Window::togglePower);
    connect(stopPower, &QPushButton::clicked, this, &Window::togglePower);
    power.changed = [this](const QString &message) {
        notify(message);
        if (page == 1)
            showPerformance();
    };
    return pageWidget;
}
void Window::showPerformance() {
    const auto &s = latest;
    const auto &item = active->resource;
    int metric = item.metric;
    auto clock = s.time ? s.time : QDateTime::currentMSecsSinceEpoch();
    cpuMode->setVisible(metric == 0);
    stopPower->setVisible(metric == 0 && power.running());
    cpuButtons->button(0)->setEnabled(cores->physicalCount() || s.cores.isEmpty());
    if (!cpuButtons->button(0)->isEnabled() && cpuButtons->checkedId() == 0)
        cpuButtons->button(1)->setChecked(true);
    bool grid = metric == 0 && cpuButtons->checkedId() != 2;
    coreBox->setVisible(grid);
    graph->setVisible(!grid);
    if (grid)
        cores->setLogical(cpuButtons->checkedId() == 1);
    else
        graph->setSeries(metric, active->series(), clock - 60000, clock);
    QString name, caption;
    QString heading = item.title;
    QList<Reading> main, specs;
    switch (metric) {
    case 0: {
        name = s.cpuName;
        caption = "利用率";
        const auto watts = s.cpuPower >= 0 ? s.cpuPower : power.value();
        const bool requestPower = s.powerDenied && !power.running() && power.available();
        const QString powerText = watts < 0 && power.running() ? "等待读数" : quantity(watts, 1, " W");
        main = {{"利用率", percent(s.cpu)},
                {"速度", freq(s.mhz), "所有在线逻辑处理器的平均频率"},
                {"CPU 功耗", powerText, "CPU 封装平均功耗（RAPL），可能包含核显。", requestPower},
                {"进程数", QString::number(s.tasks.size())},
                {"线程数", QString::number(s.threads)},
                {"封装温度", degree(s.temp)},
                {"用户态", percent(s.cpuUser), "包含调整过优先级的用户进程"},
                {"内核态", percent(s.cpuSystem), "包含硬件中断与软中断处理时间"},
                {"I/O 等待", percent(s.cpuWait), "CPU 空闲时等待 I/O 的时间占比"}};
        specs = {{"基准速度", freq(s.baseMhz)},
                 {"最高频率", freq(s.maxMhz)},
                 {"内核", cores->physicalCount() ? QString::number(cores->physicalCount()) : "—"},
                 {"逻辑处理器", QString::number(s.cores.size())},
                 {"睿频", s.turbo},
                 {"电源策略", s.policy.isEmpty() ? "—" : s.policy},
                 {"1 分钟负载", quantity(s.load1, 2), "可运行或处于不可中断睡眠的任务平均数"},
                 {"上下文切换", quantity(s.contextRate, 0, " 次/秒")},
                 {"硬件中断", quantity(s.irqRate, 0, " 次/秒")}};
        break;
    }
    case 1:
        name = sizeText(s.total);
        caption = "内存使用率";
        main = {{"使用中", sizeText(s.total - s.available)},
                {"可用", sizeText(s.available)},
                {"利用率", percent(s.memory())}};
        specs = {{"物理内存", sizeText(s.total)},
                 {"交换空间", sizeText(s.swap)},
                 {"交换空间已用", sizeText(s.swap - s.swapFree)},
                 {"交换空间可用", sizeText(s.swapFree)}};
        break;
    case 2: {
        const auto it =
            std::find_if(s.disks.cbegin(), s.disks.cend(), [&](const Disk &d) { return d.name == item.id; });
        if (it == s.disks.cend())
            break;
        const auto &disk = *it;
        heading = "磁盘  " + disk.name;
        name = disk.model;
        caption = "磁盘传输速率";
        const QString latency = "采样间隔内已完成请求的平均耗时。没有完成请求时显示 —。";
        main = {{"活动时间", percent(disk.busy)},
                {"读取速度", sizeText(disk.read, true)},
                {"写入速度", sizeText(disk.write, true)},
                {"在途 I/O", quantity(disk.inFlight), "当前正在处理的 I/O 请求数"},
                {"读取 IOPS", quantity(disk.readIops, 1), "每秒完成的读取请求数"},
                {"写入 IOPS", quantity(disk.writeIops, 1), "每秒完成的写入请求数"},
                {"温度", degree(disk.temp)},
                {"读取延迟", quantity(disk.readLatency, 2, " ms"), latency},
                {"写入延迟", quantity(disk.writeLatency, 2, " ms"), latency}};
        specs = diskSpecs(disk);
        break;
    }
    case 3:
        name = s.adapters;
        caption = "网络吞吐量";
        main = {{"发送", sizeText(s.up, true)},
                {"接收", sizeText(s.down, true)},
                {"合计", sizeText(s.metric(3), true)}};
        specs = {{"统计范围", "非回环接口"}};
        break;
    case 4: {
        const auto it =
            std::find_if(s.gpus.cbegin(), s.gpus.cend(), [&](const Graphics &g) { return g.id == item.id; });
        if (it == s.gpus.cend())
            break;
        const auto &gpu = *it;
        name = gpu.name;
        heading = "GPU " + QString::number(it - s.gpus.cbegin()) + "  ·  " + item.title;
        caption = gpu.estimated ? "利用率（当前用户最忙引擎估算）" : "GPU 利用率";
        main = {{"利用率", percent(gpu.usage)}, {"核心频率", quantity(gpu.mhz, 0, " MHz")}};
        specs = {{"驱动程序", gpu.driver}, {"设备地址", gpu.id}};
        if (gpu.driver == "i915" || gpu.driver == "xe") {
            auto engine = [&](const QByteArray &key) { return percent(gpu.engines.value(key, -1)); };
            main += QList<Reading>{{"RC6 驻留", percent(gpu.rc6), "GPU 处于 RC6 低功耗状态的时间占比"},
                                   {"渲染引擎", engine("render")},
                                   {"复制引擎", engine("copy")},
                                   {"GPU 客户端", quantity(gpu.clients), "当前用户可读取的 DRM 客户端数量"},
                                   {"视频编解码", engine("video")},
                                   {"视频增强", engine("video-enhance")}};
            specs += QList<Reading>{{"最低频率", quantity(gpu.minMhz, 0, " MHz")},
                                    {"最高频率", quantity(gpu.maxMhz, 0, " MHz")}};
        } else {
            main += QList<Reading>{{"GPU 功耗", quantity(gpu.power, 1, " W")},
                                   {"温度", degree(gpu.temp)},
                                   {"显存频率", quantity(gpu.memoryMhz, 0, " MHz")},
                                   {"显存读写", percent(gpu.memoryBusy), "显存发生读写的时间占比"},
                                   {"视频编码", percent(gpu.encoder)},
                                   {"视频解码", percent(gpu.decoder)},
                                   {"已用显存", sizeText(gpu.used)}};
            if (gpu.pstate >= 0)
                specs.append({"性能状态", "P" + QString::number(gpu.pstate), "P0 为最高性能状态"});
            if (gpu.pcieGen > 0 && gpu.pcieWidth > 0)
                specs.append({"PCIe 链路", QString("Gen %1 ×%2").arg(gpu.pcieGen).arg(gpu.pcieWidth)});
        }
        if (gpu.total > 0) {
            specs.append({"显存容量", sizeText(gpu.total)});
            specs.append({"空闲显存", sizeText(gpu.free)});
        } else if (gpu.kind == "核显")
            specs.append(Reading{"显存类型", "共享系统内存"});
        break;
    }
    }
    graph->setCaption(caption);
    resourceTitle->setText(heading);
    device->setText(name);
    device->setToolTip(name);
    details->setReadings(main, specs);
}

QWidget *Window::archive() {
    auto box = panel();
    auto v = ui::column(box);
    v->setContentsMargins(1, 15, 1, 8);
    auto head = ui::row();
    head->setContentsMargins(17, 0, 17, 0);
    v->addLayout(head);
    historyMetric = new QComboBox;
    historyMetric->setObjectName("historyMetric");
    range = new QComboBox;
    range->addItems({"最近 5 分钟", "最近 1 小时", "最近 24 小时"});
    historyNote = ui::label("", "desc");
    head->addWidget(historyMetric);
    head->addWidget(range);
    head->addStretch();
    head->addWidget(historyNote);
    past = new Chart;
    past->setCursor(Qt::CrossCursor);
    v->addWidget(past, 4);
    past->picked = [this](qint64 ms) {
        selection = ms;
        showHistory();
    };
    auto line = ui::row();
    line->setContentsMargins(17, 0, 17, 0);
    v->addLayout(line);
    moment = ui::label("", "h2");
    line->addWidget(moment);
    line->addStretch();
    auto follow = ui::button("跟随最新", "refresh");
    line->addWidget(follow);
    ranking = ui::table();
    v->addWidget(ranking, 5);
    auto latestFrame = [this] {
        selection = 0;
        showHistory();
    };
    connect(historyMetric, &QComboBox::currentIndexChanged, this, latestFrame);
    connect(range, &QComboBox::currentIndexChanged, this, latestFrame);
    connect(follow, &QPushButton::clicked, this, latestFrame);
    return box;
}
void Window::historyChoices() {
    QSignalBlocker block(historyMetric);
    const auto old = historyMetric->currentData();
    historyMetric->clear();
    auto add = [this](const QString &title, int metric, const QString &id = {}) {
        historyMetric->addItem(title, QVariantList{metric, id});
    };
    for (const auto *card : std::as_const(cards)) {
        const auto &item = card->resource;
        add(item.metric == 2 ? "磁盘  " + item.title : item.title, item.metric, item.id);
    }
    add("磁盘合计", 2);
    int previous = historyMetric->findData(old);
    historyMetric->setCurrentIndex(qMax(0, previous));
    if (previous < 0)
        selection = 0;
}
void Window::showHistory() {
    const int mins[] = {5, 60, 1440};
    const auto resource = historyMetric->currentData().toList();
    int index = resource.value(0).toInt();
    qint64 last = QDateTime::currentMSecsSinceEpoch(), first = last - mins[range->currentIndex()] * 60000LL;
    auto points = history.range(first, index, resource.value(1).toString());
    if (selection < first || points.empty())
        selection = 0;
    qint64 selected = selection ? selection : points.isEmpty() ? 0 : points.last().time;
    past->setSeries(index, points, first, last, selected);
    historyNote->setText(!history.ready() ? "历史数据库不可用"
                         : !record        ? "已关闭记录"
                                          : "每 5 秒采样  ·  点击曲线查看当时的进程");
    auto leaders = history.leaders(selected);
    if (index == 1)
        std::sort(leaders.begin(), leaders.end(), [](auto &a, auto &b) { return a.rss > b.rss; });
    QList<QStringList> data;
    for (auto &p : leaders)
        data.append({p.name, QString::number(p.pid), percent(p.cpu), sizeText(p.rss)});
    moment->setText(selected ? QDateTime::fromMSecsSinceEpoch(selected).toString("MM-dd  HH:mm:ss") +
                                   "    CPU 与内存占用最高的进程"
                             : "暂无进程快照");
    if (ranking->property("sample").toLongLong() != selected || ranking->property("index").toInt() != index ||
        !ranking->columnCount()) {
        ranking->setProperty("sample", selected);
        ranking->setProperty("index", index);
        ui::fillTable(ranking, {"进程", "PID", "CPU", "内存"}, data);
        for (int i = 1; i < 4; ++i)
            ranking->setColumnWidth(i, 148);
    }
}

QWidget *Window::utilities() {
    auto box = panel();
    auto v = ui::column(box);
    v->setContentsMargins(1, 15, 1, 8);
    auto h = ui::row();
    h->setContentsMargins(16, 0, 16, 0);
    v->addLayout(h);
    scope = new QComboBox;
    scope->setObjectName("scope");
    scope->addItems({"我的服务", "系统服务"});
    scope->setMinimumWidth(126);
    h->addWidget(scope);
    toolNote = ui::label("", "desc");
    toolNote->setWordWrap(true);
    h->addWidget(toolNote, 1);
    removeStartupButton = ui::button("删除启动项", "delete", "danger");
    removeStartupButton->setObjectName("removeStartup");
    removeStartupButton->hide();
    h->addWidget(removeStartupButton);
    apply = ui::button("操作");
    apply->setObjectName("applyAction");
    h->addWidget(apply);
    auto inputs = ui::row();
    inputs->setContentsMargins(16, 0, 16, 0);
    v->addLayout(inputs);
    filePath = new QLineEdit;
    filePath->setPlaceholderText("文件或目录的绝对路径，回车查询");
    browse = ui::button("选择文件");
    folder = ui::button("选择目录", "folder");
    inputs->addWidget(filePath, 1);
    inputs->addWidget(browse);
    inputs->addWidget(folder);
    records = ui::table();
    records->setObjectName("records");
    v->addWidget(records, 1);
    connect(records, &QTableWidget::itemSelectionChanged, this, &Window::updateAction);
    connect(records, &QTableWidget::cellDoubleClicked, this, [this](int row, int) {
        if (page != 5 && page != 6)
            return;
        int pid = records->item(row, 1)->text().toInt();
        if (!pid) {
            notify("没有可用的进程信息");
            return;
        }
        auto live = taskByPid(pid);
        if (!live || live->name != records->item(row, 0)->text()) {
            notify("进程已结束或身份已变化，请刷新列表");
            return;
        }
        navigate(0);
        if (!processes->reveal(pid))
            notify("当前采样中没有该进程");
    });
    connect(apply, &QPushButton::clicked, this, &Window::toolAction);
    connect(removeStartupButton, &QPushButton::clicked, this, &Window::deleteStartups);
    connect(scope, &QComboBox::currentIndexChanged, this, [this] {
        if (page == 4)
            records->setSelectionMode(scope->currentIndex() == 0 ? QAbstractItemView::ExtendedSelection
                                                                 : QAbstractItemView::SingleSelection);
        records->clearSelection();
        records->setRowCount(0);
        populateRecords();
    });
    connect(browse, &QPushButton::clicked, this,
            [this] { setPath(QFileDialog::getOpenFileName(this, "查找文件占用")); });
    connect(folder, &QPushButton::clicked, this,
            [this] { setPath(QFileDialog::getExistingDirectory(this, "查找目录占用")); });
    connect(filePath, &QLineEdit::returnPressed, this, &Window::populateRecords);
    return box;
}
void Window::populateRecords() {
    if (page < 3 || page > 6)
        return;
    auto id = ++request;
    auto current = page;
    bool system = scope->currentIndex() == 1;
    auto path = filePath->text();
    auto tasks = latest.tasks;
    const auto personalStartups = startupFolder();
    const auto systemStartups = systemStartupDirectories();
    updateAction();
    reload->setEnabled(true);
    if (current == 6 && path.isEmpty()) {
        toolNote->setText(descriptions[3]);
        records->setRowCount(0);
        return;
    }
    toolNote->setText("正在读取…");
    reload->setEnabled(false);
    apply->setEnabled(false);
    removeStartupButton->setEnabled(false);
    auto watcher = new QFutureWatcher<Records>(this);
    connect(watcher, &QFutureWatcher<Records>::finished, this, [this, watcher, id] {
        watcher->deleteLater();
        if (id != request)
            return;
        const auto result = watcher->result();
        reload->setEnabled(true);
        records->setSortingEnabled(false);
        ui::fillTable(records, result.headers, result.rows, page == 6 ? 3 : page == 5 ? 4 : 0);
        records->sortByColumn(0, Qt::AscendingOrder);
        records->setSortingEnabled(true);
        const bool startupSystem = page == 4 && scope->currentIndex() == 1;
        const QString note = page == 4 ? (startupSystem ? startupSystemNote : descriptions[1])
                                       : descriptions[qBound(0, page - 3, descriptions.size() - 1)];
        toolNote->setText(result.error.isEmpty() ? QString("%1 项   ·   ").arg(result.rows.size()) + note +
                                                       (page >= 5 ? " 双击定位进程。" : "")
                                                 : result.error);
        filter();
        updateAction();
    });
    watcher->setFuture(QtConcurrent::run([current, system, path, tasks, personalStartups, systemStartups] {
        switch (current) {
        case 3:
            return services(system);
        case 4:
            return system ? systemStartupEntries(personalStartups, systemStartups)
                          : startupEntries(personalStartups);
        case 5:
            return sockets();
        default:
            return holders(path, tasks);
        }
    }));
}
void Window::filter() {
    auto q = search->text().trimmed();
    if (page == 0) {
        processes->search(q);
        return;
    }
    if (page < 3 || page > 6)
        return;
    records->clearSelection();
    for (int i = 0; i < records->rowCount(); ++i) {
        bool match = false;
        for (int j = 0; j < records->columnCount(); ++j)
            if (auto c = records->item(i, j); c && c->text().contains(q, Qt::CaseInsensitive)) {
                match = true;
                break;
            }
        records->setRowHidden(i, !match);
    }
}
void Window::updateAction() {
    if (page != 3 && page != 4)
        return;
    const auto rows = records->selectionModel()->selectedRows();
    const int r = rows.size() == 1 ? rows.first().row() : -1;
    const bool selected = r >= 0 && records->item(r, 1);
    const QString status = selected ? records->item(r, 1)->text() : QString();
    const bool enabled = selected && (page == 3 ? status == "活动" : status.startsWith("已启用"));
    apply->setText(page == 3 ? (enabled ? "停止服务" : "启动服务") : (enabled ? "禁用启动项" : "启用启动项"));
    apply->setEnabled(selected && reload->isEnabled() && (page == 4 || scope->currentIndex() == 0));
    apply->setToolTip(page == 4 && rows.size() > 1 ? "请只选择一个启动项进行启用或禁用" : QString());
    if (removeStartupButton) {
        const bool personal = page == 4 && scope->currentIndex() == 0;
        const int count = rows.size();
        removeStartupButton->setVisible(personal);
        const QString label = count > 1 ? QString("删除启动项 (%1)").arg(count) : "删除启动项";
        if (removeStartupButton->text() != label) {
            removeStartupButton->setText(label);
            removeStartupButton->setMinimumWidth(removeStartupButton->sizeHint().width());
        }
        removeStartupButton->setEnabled(personal && count > 0 && reload->isEnabled());
        removeStartupButton->setToolTip(personal ? "永久删除选中的个人启动文件，不会卸载应用或删除应用数据"
                                                 : QString());
    }
}
void Window::deleteStartups() {
    if (page != 4 || scope->currentIndex() != 0 || !removeStartupButton->isEnabled())
        return;
    QStringList files, paths;
    for (const auto &idx : records->selectionModel()->selectedRows()) {
        auto item = records->item(idx.row(), 2);
        if (!item || files.contains(item->text()))
            continue;
        files << item->text();
        paths << QDir(startupFolder()).filePath(item->text());
    }
    if (files.isEmpty())
        return;
    QMessageBox ask(QMessageBox::Warning, "永久删除启动项", "", QMessageBox::Yes | QMessageBox::Cancel, this);
    ask.setTextFormat(Qt::PlainText);
    ask.setText(QString("永久删除选中的 %1 个启动项文件？\n仅删除启动文件，不会卸载应用或删除应用数据。"
                        "删除后无法通过回收站恢复。")
                    .arg(files.size()));
    ask.setInformativeText("将永久删除以下文件：\n" + paths.join('\n'));
    ask.setDefaultButton(QMessageBox::Cancel);
    if (auto yes = ask.button(QMessageBox::Yes))
        yes->setText("永久删除");
    if (ask.exec() != QMessageBox::Yes)
        return;
    QStringList failures;
    int removed = 0;
    for (int i = 0; i < files.size(); ++i) {
        auto error = removeStartup(startupFolder(), files[i]);
        if (error.isEmpty()) {
            ++removed;
        } else {
            failures << paths.value(i) + "：" + error;
        }
    }
    populateRecords();
    if (!failures.isEmpty())
        QMessageBox::warning(this, "部分启动项未删除", failures.join('\n'));
    else
        notify(QString("已永久删除 %1 个启动项").arg(removed));
}
void Window::toolAction() {
    const auto rows = records->selectionModel()->selectedRows();
    const int r = rows.size() == 1 ? rows.first().row() : -1;
    if (!apply->isEnabled() || r < 0 || !records->item(r, 0))
        return;
    const bool service = page == 3;
    if ((service && scope->currentIndex() != 0) || (!service && page != 4))
        return;
    const bool system = !service && scope->currentIndex() == 1;
    const auto key = records->item(r, service ? 0 : 2)->text();
    auto verb = apply->text();
    bool enable = verb.startsWith("启动") || verb.startsWith("启用");
    QMessageBox ask(QMessageBox::Question, verb, "", QMessageBox::Yes | QMessageBox::Cancel, this);
    ask.setTextFormat(Qt::PlainText);
    if (service) {
        ask.setText("确认" + verb + "？\n" + key);
        ask.setInformativeText("将改变当前用户的服务状态，可能影响桌面应用。");
    } else {
        const auto personalPath = QDir(startupFolder()).filePath(key);
        ask.setText("确认" + verb + "？\n" + records->item(r, 0)->text());
        ask.setInformativeText(
            system ? "不会修改系统原件。将在个人启动目录创建或更新 Hidden 覆盖，下次登录生效。\n"
                     "个人覆盖文件：" +
                         personalPath
                   : "仅修改个人启动文件中的 Hidden 设置，下次登录生效。\n文件：" + personalPath);
    }
    ask.setDefaultButton(QMessageBox::Cancel);
    if (ask.exec() != QMessageBox::Yes)
        return;
    if (!service) {
        auto error = system ? setSystemStartup(startupFolder(), key, enable, systemStartupDirectories())
                            : setStartup(startupFolder(), key, enable);
        if (!error.isEmpty())
            QMessageBox::warning(this, "操作失败", error);
        else
            notify(system ? (enable ? "已启用系统启动项（个人覆盖）" : "已禁用系统启动项（个人覆盖）")
                          : (enable ? "已启用启动项" : "已禁用启动项"));
        populateRecords();
        return;
    }
    auto w = new QFutureWatcher<QString>(this);
    apply->setDisabled(true);
    connect(w, &QFutureWatcher<QString>::finished, this, [this, w] {
        w->deleteLater();
        if (!w->result().isEmpty())
            QMessageBox::warning(this, "服务操作失败", w->result());
        if (page == 3)
            populateRecords();
    });
    w->setFuture(QtConcurrent::run([key, enable] { return changeService(key, enable); }));
}
void Window::locateProcess() {
    if (locating)
        return;
    auto bus = QDBusConnection::sessionBus();
    if (!bus.isConnected() || !bus.interface() || !bus.interface()->isServiceRegistered("org.kde.KWin")) {
        notify("当前桌面未提供 KWin 窗口定位");
        return;
    }
    locating = true;
    processes->setLocating(true);
    const bool fullScreen = isFullScreen(), maximized = isMaximized();
    hide();
    QTimer::singleShot(130, this, [this, fullScreen, maximized] {
        if (!locating)
            return;
        auto call =
            QDBusMessage::createMethodCall("org.kde.KWin", "/KWin", "org.kde.KWin", "queryWindowInfo");
        auto *watcher =
            new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call, 300000), this);
        connect(watcher, &QDBusPendingCallWatcher::finished, this,
                [this, watcher, fullScreen, maximized](QDBusPendingCallWatcher *pending) {
                    watcher->deleteLater();
                    locating = false;
                    processes->setLocating(false);
                    showWindow();
                    if (fullScreen)
                        showFullScreen();
                    else if (maximized)
                        showMaximized();
                    if (pending->isError()) {
                        const auto name = pending->error().name();
                        if (name == "org.kde.KWin.Error.UserCancel")
                            notify("已取消定位");
                        else if (name == "org.kde.KWin.Error.InvalidWindow")
                            notify("所选对象不是可定位的应用窗口");
                        else
                            notify("无法读取所选窗口，请稍后重试");
                        return;
                    }
                    const QVariantMap info = qdbus_cast<QVariantMap>(pending->reply().arguments().value(0));
                    if (info.isEmpty()) {
                        notify("已取消定位");
                        return;
                    }
                    bool ok = false;
                    int pid = info.value("pid").toInt(&ok);
                    if (!ok || pid <= 0) {
                        notify("所选窗口没有可定位的进程");
                        return;
                    }
                    if (!taskByPid(pid)) {
                        notify("窗口所属进程已结束");
                        return;
                    }
                    if (!search->text().isEmpty())
                        search->clear();
                    processes->reveal(pid);
                    processes->inspectPid(pid);
                });
    });
}
void Window::setPath(const QString &path) {
    if (path.isEmpty())
        return;
    filePath->setText(path);
    if (page != 6)
        navigate(6);
    else
        populateRecords();
}
void Window::dragEnterEvent(QDragEnterEvent *e) {
    if (e->mimeData()->hasUrls() && e->mimeData()->urls().first().isLocalFile())
        e->acceptProposedAction();
}
void Window::dropEvent(QDropEvent *e) {
    if (e->mimeData()->hasUrls()) {
        setPath(e->mimeData()->urls().first().toLocalFile());
        e->acceptProposedAction();
    }
}
void Window::newTask() {
    QDialog d(this);
    d.setWindowTitle("运行新任务");
    d.resize(490, 150);
    auto layout = new QVBoxLayout(&d);
    layout->setSpacing(12);
    layout->addWidget(ui::label("输入程序和参数。包含空格的路径请用双引号包围。", "desc"));
    auto entry = new QLineEdit;
    entry->setPlaceholderText("例如：dolphin");
    layout->addWidget(entry);
    auto bar = ui::row();
    layout->addLayout(bar);
    auto choose = ui::button("浏览…");
    auto ok = ui::button("运行", "play", "primary");
    ok->setDefault(true);
    bar->addWidget(choose);
    bar->addStretch();
    bar->addWidget(ok);
    connect(choose, &QPushButton::clicked, &d, [&d, entry] {
        auto path = QFileDialog::getOpenFileName(&d, "选择可执行程序", "/usr/bin");
        if (!path.isEmpty())
            entry->setText('"' + path + '"');
    });
    connect(ok, &QPushButton::clicked, &d, [entry, &d] {
        auto parts = QProcess::splitCommand(entry->text());
        if (parts.isEmpty())
            return;
        auto exe = parts.takeFirst();
        if (QProcess::startDetached(exe, parts, QDir::homePath()))
            d.accept();
        else
            QMessageBox::warning(&d, "启动失败", "无法运行指定程序，请核对路径与执行权限。");
    });
    d.exec();
}
QWidget *Window::preferences() {
    auto box = panel();
    auto v = ui::column(box, 17);
    v->setContentsMargins(25, 22, 25, 20);
    auto option = [&](QString text, QWidget *control) {
        auto h = ui::row();
        h->addWidget(ui::label(text));
        h->addStretch();
        h->addWidget(control);
        v->addLayout(h);
    };
    v->addWidget(ui::label("显示与采样", "h2"));
    auto theme = new QComboBox;
    theme->addItems({"跟随系统", "浅色", "深色"});
    theme->setCurrentIndex(settings.value("theme", 0).toInt());
    option("外观", theme);
    auto speed = new QComboBox;
    QList<int> times = {500, 1000, 2000, 5000};
    for (int n : times)
        speed->addItem(QString("%1 秒").arg(n / 1000.), n);
    speed->setCurrentIndex(times.indexOf(interval));
    option("刷新间隔", speed);
    auto trayCheck = new QCheckBox("关闭窗口时最小化到系统托盘");
    trayCheck->setEnabled(QSystemTrayIcon::isSystemTrayAvailable());
    background = settings.value("background", false).toBool() && trayCheck->isEnabled();
    trayCheck->setChecked(background);
    v->addWidget(trayCheck);
    connect(trayCheck, &QCheckBox::toggled, this, [this](bool on) {
        background = on;
        settings.setValue("background", on);
        if (tray)
            tray->setVisible(on);
    });
    connect(speed, &QComboBox::currentIndexChanged, this, [this, speed] {
        interval = speed->currentData().toInt();
        timer.setInterval(interval);
        settings.setValue("interval", interval);
        liveStatus();
    });
    connect(theme, &QComboBox::currentIndexChanged, this, [this](int i) {
        settings.setValue("theme", i);
        ui::applyTheme(i);
        liveStatus();
    });
    v->addSpacing(7);
    v->addWidget(ui::label("历史记录与隐私", "h2"));
    auto capture = new QCheckBox("在本机记录最近 24 小时的资源使用情况");
    capture->setChecked(record);
    capture->setEnabled(history.ready());
    v->addWidget(capture);
    auto hint = ui::label("每约 5 秒保存一次系统读数，以及 CPU 和内存占用前 8 名的进程名称、PID "
                          "和占用值。暂停或退出时停止采样。不会记录命令行、文件路径或网络地址。",
                          "desc");
    hint->setWordWrap(true);
    v->addWidget(hint);
    connect(capture, &QCheckBox::toggled, this, [this](bool on) {
        record = on;
        settings.setValue("record", on);
    });
    auto clear = ui::button("清除历史记录", {}, "danger");
    v->addWidget(clear, 0, Qt::AlignLeft);
    connect(clear, &QPushButton::clicked, this, [this] {
        if (QMessageBox::question(this, "清除历史记录", "永久删除本机的采样历史？",
                                  QMessageBox::Yes | QMessageBox::Cancel,
                                  QMessageBox::Cancel) == QMessageBox::Yes) {
            selection = 0;
            notify(history.clear() ? "已清除历史记录" : "清除失败");
        }
    });
    v->addStretch();
    v->addWidget(
        ui::label(windowTitle() + "  " MONITOR_VERSION "     ·     " + QSysInfo::kernelVersion(), "desc"));
    v->addWidget(ui::label(
        "Ctrl+1 至 Ctrl+9 切换页面     ·     Ctrl+F 搜索     ·     Ctrl+N 运行新任务     ·     空格 暂停采样",
        "small"));
    return box;
}
void Window::initTray() {
    if (!QSystemTrayIcon::isSystemTrayAvailable())
        return;
    tray = new QSystemTrayIcon(windowIcon(), this);
    auto menu = new QMenu(this);
    menu->addAction("显示 Nyamonitor", this, &Window::showWindow);
    menu->addAction("退出", this, [this] {
        background = false;
        close();
        qApp->quit();
    });
    tray->setContextMenu(menu);
    tray->setVisible(background);
    connect(tray, &QSystemTrayIcon::activated, this, [this](auto reason) {
        if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick)
            showWindow();
    });
}
void Window::showWindow() {
    if (isMinimized())
        showNormal();
    else
        show();
    raise();
    activateWindow();
}
void Window::closeEvent(QCloseEvent *e) {
    settings.setValue("geometry", saveGeometry());
    if (background && tray && tray->isVisible() && QSystemTrayIcon::isSystemTrayAvailable()) {
        hide();
        e->ignore();
    } else
        e->accept();
}
