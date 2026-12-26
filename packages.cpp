#include "packages.h"
#include <QFutureWatcher>
#include <QProcess>
#include <QStandardPaths>
#include <QtConcurrent>

namespace {
struct CommandResult {
    bool started = false, finished = false, timedOut = false;
    int exit = -1;
    QByteArray out, err;
    QString error;
};
CommandResult runYay(const QString &executable, const QStringList &args, int timeoutMs) {
    CommandResult result;
    QProcess process;
    auto env = QProcessEnvironment::systemEnvironment();
    env.insert("LC_ALL", "C");
    env.insert("LANG", "C");
    process.setProcessEnvironment(env);
    process.start(executable, args, QIODevice::ReadOnly);
    if (!process.waitForStarted(2000)) {
        result.error = "无法启动 yay：" + process.errorString();
        return result;
    }
    result.started = true;
    if (!process.waitForFinished(timeoutMs)) {
        process.kill();
        process.waitForFinished(500);
        result.out = process.readAllStandardOutput();
        result.err = process.readAllStandardError();
        result.timedOut = true;
        result.error = "yay 执行超时";
        return result;
    }
    result.finished = true;
    result.out = process.readAllStandardOutput();
    result.err = process.readAllStandardError();
    if (process.exitStatus() != QProcess::NormalExit) {
        result.error = "yay 异常退出";
        return result;
    }
    result.exit = process.exitCode();
    return result;
}
QString stderrText(const CommandResult &result) {
    auto text = QString::fromUtf8(result.err).trimmed();
    if (text.size() > 360)
        text = text.left(360) + "…";
    return text;
}
QString failureText(const CommandResult &result, const QString &fallback) {
    if (!result.error.isEmpty())
        return result.error;
    const auto text = stderrText(result);
    return text.isEmpty() ? fallback : text;
}
QString missingYay() {
    return "未找到 yay，请先安装 AUR 助手 yay。";
}
} // namespace

bool validPackageName(const QString &name) {
    if (name.isEmpty() || name.size() > 200)
        return false;
    if (name[0] == '-' || name[0] == '.')
        return false;
    static const QString allowed = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789@._+-";
    for (const QChar c : name)
        if (!allowed.contains(c))
            return false;
    return true;
}

QString packageSource(bool aur, const QString &repository) {
    if (aur)
        return "AUR";
    if (!repository.isEmpty())
        return "官方仓库 · " + repository;
    return "官方仓库";
}

QStringList packageCommand(PackageAction action, const QStringList &packages) {
    QStringList names;
    for (const auto &name : packages)
        if (validPackageName(name) && !names.contains(name))
            names << name;
    switch (action) {
    case PackageAction::Install:
    case PackageAction::Upgrade:
        if (names.isEmpty())
            return {};
        return QStringList{"yay", "-S"} + names;
    case PackageAction::Remove:
        if (names.isEmpty())
            return {};
        return QStringList{"yay", "-Rns"} + names;
    case PackageAction::UpgradeSystem:
        return {"yay", "-Syu"};
    case PackageAction::UpgradeAur:
        return {"yay", "-Sua"};
    case PackageAction::RefreshDatabase:
        return {"yay", "-Sy"};
    case PackageAction::CleanCache:
        return {"yay", "-Sc"};
    }
    return {};
}

QString packageCommandText(const QStringList &command) {
    return command.join(' ');
}

QSet<QString> parseForeignPackages(const QString &output) {
    QSet<QString> names;
    for (auto line : output.split('\n', Qt::SkipEmptyParts)) {
        line = line.trimmed();
        if (line.isEmpty())
            continue;
        const auto parts = line.split(' ', Qt::SkipEmptyParts);
        if (parts.size() >= 2 && validPackageName(parts.first()))
            names.insert(parts.first());
    }
    return names;
}

QList<InstalledPackage> parseInstalledPackages(const QString &output, const QSet<QString> &foreign) {
    QList<InstalledPackage> packages;
    QSet<QString> seen;
    for (auto line : output.split('\n', Qt::SkipEmptyParts)) {
        line = line.trimmed();
        if (line.isEmpty())
            continue;
        const auto parts = line.split(' ', Qt::SkipEmptyParts);
        if (parts.size() < 2 || !validPackageName(parts[0]) || seen.contains(parts[0]))
            continue;
        seen.insert(parts[0]);
        packages.append({parts[0], parts[1], foreign.contains(parts[0])});
    }
    std::sort(packages.begin(), packages.end(), [](const auto &a, const auto &b) { return a.name < b.name; });
    return packages;
}

QList<PackageUpdate> parsePackageUpdates(const QString &output, const QSet<QString> &foreign) {
    QList<PackageUpdate> updates;
    QSet<QString> seen;
    static const QRegularExpression pattern("^(\\S+)\\s+(\\S+)\\s+->\\s+(\\S+)(?:\\s+.*)?$");
    for (auto line : output.split('\n', Qt::SkipEmptyParts)) {
        line = line.trimmed();
        const auto match = pattern.match(line);
        if (!match.hasMatch())
            continue;
        const auto name = match.captured(1);
        if (!validPackageName(name) || seen.contains(name))
            continue;
        seen.insert(name);
        updates.append({name, match.captured(2), match.captured(3), foreign.contains(name)});
    }
    std::sort(updates.begin(), updates.end(), [](const auto &a, const auto &b) { return a.name < b.name; });
    return updates;
}

QList<SearchPackage> parsePackageSearch(const QString &output) {
    QList<SearchPackage> results;
    QSet<QString> seen;
    static const QRegularExpression header("^([^\\s/]+)/(\\S+)\\s+(\\S+)(.*)$");
    for (const auto &raw : output.split('\n')) {
        if (raw.trimmed().isEmpty())
            continue;
        if (raw.at(0).isSpace()) {
            if (results.isEmpty())
                continue;
            auto &item = results.last();
            if (!item.description.isEmpty())
                item.description += ' ';
            item.description += raw.trimmed();
            continue;
        }
        const auto match = header.match(raw);
        if (!match.hasMatch())
            continue;
        const auto repository = match.captured(1);
        const auto name = match.captured(2);
        if (!validPackageName(name) || seen.contains(name + '/' + repository))
            continue;
        const auto rest = match.captured(4);
        seen.insert(name + '/' + repository);
        results.append({name,
                        match.captured(3),
                        repository,
                        {},
                        false,
                        repository.compare("aur", Qt::CaseInsensitive) == 0});
        auto &item = results.last();
        item.installed = rest.contains("(Installed", Qt::CaseInsensitive) || rest.contains("已安装");
    }
    for (auto &item : results) {
        if (item.description.isEmpty())
            item.description = "—";
    }
    return results;
}

PackageSnapshot readLocalPackages() {
    PackageSnapshot result;
    const auto executable = QStandardPaths::findExecutable("yay");
    if (executable.isEmpty()) {
        result.installedError = missingYay();
        result.updatesError = result.installedError;
        return result;
    }
    const auto installed = runYay(executable, {"-Q"}, 15000);
    if (!installed.started || !installed.finished || !installed.error.isEmpty() || installed.exit != 0)
        result.installedError = failureText(installed, "yay -Q 执行失败");
    if (installed.started && installed.finished)
        result.installed = parseInstalledPackages(QString::fromUtf8(installed.out));

    QSet<QString> foreign;
    const auto foreignResult = runYay(executable, {"-Qm"}, 15000);
    if (foreignResult.started && foreignResult.finished && foreignResult.error.isEmpty() &&
        foreignResult.exit == 0)
        foreign = parseForeignPackages(QString::fromUtf8(foreignResult.out));
    for (auto &package : result.installed)
        package.aur = foreign.contains(package.name);

    const auto updates = runYay(executable, {"-Qu", "--color", "never"}, 20000);
    if (!updates.started || !updates.finished || !updates.error.isEmpty()) {
        result.updatesError = failureText(updates, "yay -Qu 执行失败");
    } else if (updates.exit != 0 && updates.out.trimmed().isEmpty()) {
        const auto error = stderrText(updates);
        if (!error.isEmpty())
            result.updatesError = error;
    } else {
        result.updates = parsePackageUpdates(QString::fromUtf8(updates.out), foreign);
    }
    return result;
}

SearchResponse searchPackages(const QString &query) {
    SearchResponse response;
    const auto term = query.trimmed();
    if (term.isEmpty())
        return response;
    const auto executable = QStandardPaths::findExecutable("yay");
    if (executable.isEmpty()) {
        response.error = missingYay();
        return response;
    }
    const auto result = runYay(executable, {"-Ss", "--color", "never", "--", term}, 30000);
    if (!result.started || !result.finished || !result.error.isEmpty()) {
        response.error = failureText(result, "yay -Ss 执行失败");
        return response;
    }
    response.items = parsePackageSearch(QString::fromUtf8(result.out));
    if (result.exit != 0 && response.items.isEmpty()) {
        const auto error = stderrText(result);
        response.error = error.isEmpty() ? "yay -Ss 执行失败" : error;
    }
    return response;
}

Packages::Packages(QWidget *parent) : QFrame(parent) {
    setObjectName("packages");
    loader = [] { return readLocalPackages(); };
    searchLoader = [](const QString &query) { return searchPackages(query); };

    auto layout = ui::column(this, 10);
    layout->setContentsMargins(13, 12, 13, 10);
    auto head = ui::row(nullptr, 8);
    auto segment = new QFrame;
    segment->setObjectName("segment");
    auto tabRow = ui::row(segment, 2);
    tabRow->setContentsMargins(2, 2, 2, 2);
    tabs = new QButtonGroup(this);
    tabs->setObjectName("packageTabs");
    tabs->setExclusive(true);
    const QStringList labels = {"已安装", "可更新", "搜索安装"};
    for (int i = 0; i < labels.size(); ++i) {
        auto button = ui::button(labels[i], {}, "tab");
        button->setCheckable(true);
        button->setChecked(i == 0);
        tabs->addButton(button, i);
        tabButtons[i] = button;
        tabRow->addWidget(button);
        connect(button, &QPushButton::clicked, this, [this, i] { setTab(i); });
    }
    head->addWidget(segment);
    sourceFilter = new QComboBox;
    sourceFilter->setObjectName("packageSourceFilter");
    sourceFilter->setMinimumWidth(118);
    sourceFilter->setToolTip("来源分类：筛选官方仓库或 AUR 包");
    sourceFilter->addItem("全部来源", -1);
    sourceFilter->addItem("官方仓库", 0);
    sourceFilter->addItem("AUR", 1);
    head->addWidget(sourceFilter);
    head->addStretch();
    refreshButton = ui::button("刷新列表", "refresh");
    refreshButton->setObjectName("packageRefresh");
    refreshButton->setToolTip("只读读取已安装包和可更新包；不会刷新包数据库");
    head->addWidget(refreshButton);
    layout->addLayout(head);

    auto context = ui::row(nullptr, 8);
    searchInput = new QLineEdit;
    searchInput->setObjectName("packageSearchInput");
    searchInput->setClearButtonEnabled(true);
    searchInput->setPlaceholderText("搜索官方仓库和 AUR 包名或描述");
    searchInput->setMinimumWidth(190);
    searchInput->setMaximumWidth(320);
    searchButton = ui::button("搜索", "search");
    searchButton->setObjectName("packageSearchButton");
    installButton = ui::button("安装选中", "plus", "primary");
    installButton->setObjectName("packageInstall");
    upgradeButton = ui::button("升级选中", "refresh", "primary");
    upgradeButton->setObjectName("packageUpgrade");
    uninstallButton = ui::button("卸载选中", "delete", "danger");
    uninstallButton->setObjectName("packageUninstall");
    context->addWidget(searchInput);
    context->addWidget(searchButton);
    context->addWidget(installButton);
    context->addWidget(upgradeButton);
    context->addWidget(uninstallButton);
    context->addStretch();
    layout->addLayout(context);

    auto maintenance = ui::row(nullptr, 8);
    maintenance->addWidget(ui::label("系统维护", "small"));
    upgradeSystemButton = ui::button("系统完整升级", "refresh");
    upgradeSystemButton->setObjectName("packageUpgradeSystem");
    upgradeAurButton = ui::button("仅升级 AUR");
    upgradeAurButton->setObjectName("packageUpgradeAur");
    refreshDbButton = ui::button("刷新包数据库");
    refreshDbButton->setObjectName("packageRefreshDb");
    cleanCacheButton = ui::button("清理 yay 缓存");
    cleanCacheButton->setObjectName("packageCleanCache");
    maintenance->addWidget(upgradeSystemButton);
    maintenance->addWidget(upgradeAurButton);
    maintenance->addWidget(refreshDbButton);
    maintenance->addWidget(cleanCacheButton);
    maintenance->addStretch();
    layout->addLayout(maintenance);

    statusLabel = ui::label("", "small");
    statusLabel->setObjectName("packageStatus");
    statusLabel->setWordWrap(true);
    layout->addWidget(statusLabel);

    auto splitter = new QSplitter(Qt::Vertical);
    splitter->setObjectName("packageSplitter");
    splitter->setChildrenCollapsible(false);
    splitter->setHandleWidth(6);
    table = ui::table();
    table->setObjectName("packageTable");
    table->setSelectionMode(QAbstractItemView::ExtendedSelection);
    splitter->addWidget(table);

    auto terminalPanel = new QFrame;
    terminalPanel->setObjectName("terminalPanel");
    auto terminalLayout = ui::column(terminalPanel, 4);
    terminalLayout->setContentsMargins(9, 6, 9, 8);
    auto terminalHead = ui::row(nullptr, 8);
    auto terminalTitle = ui::label("内嵌终端", "terminalTitle");
    terminalStatus = ui::label("尚未运行命令", "small");
    terminalStatus->setObjectName("terminalStatus");
    terminalStatus->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    interruptButton = ui::button("发送 Ctrl+C");
    interruptButton->setObjectName("terminalInterrupt");
    interruptButton->setToolTip("向当前终端命令发送 Ctrl+C；个别 yay / pacman 步骤可能需要再次确认");
    terminalHead->addWidget(terminalTitle);
    terminalHead->addWidget(terminalStatus, 1);
    terminalHead->addWidget(interruptButton);
    terminalLayout->addLayout(terminalHead);
    terminal = new TerminalWidget;
    terminal->setObjectName("packageTerminal");
    terminalLayout->addWidget(terminal, 1);
    splitter->addWidget(terminalPanel);
    splitter->setStretchFactor(0, 1);
    splitter->setStretchFactor(1, 0);
    splitter->setSizes({250, 185});
    layout->addWidget(splitter, 1);

    connect(refreshButton, &QPushButton::clicked, this, &Packages::refreshLists);
    connect(sourceFilter, &QComboBox::currentIndexChanged, this, [this] {
        rebuildTable();
        updateStatus();
        updateActions();
    });
    connect(searchButton, &QPushButton::clicked, this, &Packages::performSearch);
    connect(searchInput, &QLineEdit::returnPressed, this, &Packages::performSearch);
    connect(searchInput, &QLineEdit::textChanged, this, [this] {
        if (currentTab == 2)
            updateActions();
    });
    connect(table, &QTableWidget::itemSelectionChanged, this, &Packages::updateActions);
    connect(interruptButton, &QPushButton::clicked, terminal, &TerminalWidget::sendInterrupt);
    connect(uninstallButton, &QPushButton::clicked, this, [this] {
        requestPackages(PackageAction::Remove, "卸载选中包",
                        "确认卸载选中的包？\nyay -Rns 会同时移除不再需要的依赖和配置文件。", "卸载");
    });
    connect(upgradeButton, &QPushButton::clicked, this,
            [this] { requestPackages(PackageAction::Upgrade, "升级选中包", "确认升级选中的包？", "升级"); });
    connect(installButton, &QPushButton::clicked, this, [this] {
        requestPackages(PackageAction::Install, "安装选中包",
                        "确认安装选中的包？AUR 包可能需要编译，并在终端中确认 PKGBUILD。", "安装");
    });
    connect(upgradeSystemButton, &QPushButton::clicked, this, [this] {
        const auto command = packageCommand(PackageAction::UpgradeSystem);
        if (confirmCommand("系统完整升级", "确认执行系统完整升级（官方仓库与 AUR）？", "升级", command))
            runAction(command);
    });
    connect(upgradeAurButton, &QPushButton::clicked, this, [this] {
        const auto command = packageCommand(PackageAction::UpgradeAur);
        if (confirmCommand("仅升级 AUR", "确认仅升级 AUR 包？", "升级", command))
            runAction(command);
    });
    connect(refreshDbButton, &QPushButton::clicked, this, [this] {
        const auto command = packageCommand(PackageAction::RefreshDatabase);
        if (confirmCommand("刷新包数据库", "确认刷新包数据库？此操作不会执行系统升级，但会访问软件源。",
                           "刷新", command))
            runAction(command);
    });
    connect(cleanCacheButton, &QPushButton::clicked, this, [this] {
        const auto command = packageCommand(PackageAction::CleanCache);
        if (confirmCommand("清理 yay 缓存", "确认清理 yay 下载的包和构建缓存？可能需要重新下载软件包。",
                           "清理", command))
            runAction(command);
    });
    terminal->finished = [this](int code, bool normal) {
        terminalStatus->setText(normal ? QString("已结束 · 退出码 %1").arg(code)
                                       : QString("已结束 · 信号 %1").arg(code));
        terminalStatus->setStyleSheet(normal && code == 0 ? QString() : "color:" + ui::tint(2).name() + ";");
        terminalStatus->setToolTip(normal && code == 0 ? "命令已成功结束" : "命令未正常完成，请查看终端输出");
        updateActions();
        refreshLists();
    };
    setTab(0);
    updateActions();
}

QStringList Packages::selectedPackages() const {
    QStringList names;
    if (!table || !table->selectionModel())
        return names;
    auto rows = table->selectionModel()->selectedRows();
    std::sort(rows.begin(), rows.end(), [](const auto &a, const auto &b) { return a.row() < b.row(); });
    for (const auto &index : rows) {
        const auto *item = table->item(index.row(), 0);
        if (item && validPackageName(item->text()) && !names.contains(item->text()))
            names << item->text();
    }
    return names;
}

void Packages::setTab(int index) {
    if (index < 0 || index > 2)
        return;
    currentTab = index;
    for (int i = 0; i < 3; ++i)
        tabButtons[i]->setChecked(i == index);
    const bool search = index == 2;
    const bool updates = index == 1;
    const bool installed = index == 0;
    searchInput->setVisible(search);
    searchButton->setVisible(search);
    installButton->setVisible(search);
    upgradeButton->setVisible(updates);
    uninstallButton->setVisible(installed);
    rebuildTable();
    updateStatus();
    updateActions();
}

void Packages::refreshLists() {
    if (loading)
        return;
    loading = true;
    updateStatus();
    updateActions();
    auto loaderCopy = loader;
    auto *watcher = new QFutureWatcher<PackageSnapshot>(this);
    connect(watcher, &QFutureWatcher<PackageSnapshot>::finished, this, [this, watcher] {
        watcher->deleteLater();
        snapshot = watcher->result();
        snapshotLoaded = true;
        loading = false;
        rebuildTable();
        updateStatus();
        updateActions();
    });
    watcher->setFuture(
        QtConcurrent::run([loaderCopy] { return loaderCopy ? loaderCopy() : PackageSnapshot{}; }));
}

void Packages::performSearch() {
    if (currentTab != 2 || searching)
        return;
    const auto query = searchInput->text().trimmed();
    if (query.isEmpty()) {
        updateStatus();
        return;
    }
    searching = true;
    searchDone = false;
    searchQuery = query;
    searchError.clear();
    const int token = ++searchToken;
    updateStatus();
    updateActions();
    auto searcher = searchLoader;
    auto *watcher = new QFutureWatcher<SearchResponse>(this);
    connect(watcher, &QFutureWatcher<SearchResponse>::finished, this, [this, watcher, token] {
        watcher->deleteLater();
        if (token != searchToken)
            return;
        const auto response = watcher->result();
        searchResults = response.items;
        searchError = response.error;
        searchDone = true;
        searching = false;
        rebuildTable();
        updateStatus();
        updateActions();
    });
    watcher->setFuture(
        QtConcurrent::run([searcher, query] { return searcher ? searcher(query) : SearchResponse{}; }));
}

bool Packages::sourceMatches(bool aur) const {
    const int source = sourceFilter ? sourceFilter->currentData().toInt() : -1;
    return source < 0 || (source == 1 ? aur : !aur);
}

QString Packages::sourceFilterName() const {
    if (!sourceFilter)
        return {};
    const int source = sourceFilter->currentData().toInt();
    return source < 0 ? QString() : sourceFilter->currentText();
}

void Packages::rebuildTable() {
    QStringList headers;
    QList<QStringList> rows;
    int stretch = 0;
    if (currentTab == 0) {
        headers = {"包名", "版本", "来源"};
        for (const auto &item : snapshot.installed)
            if (sourceMatches(item.aur))
                rows.append({item.name, item.version, packageSource(item.aur)});
    } else if (currentTab == 1) {
        headers = {"包名", "当前版本", "新版本", "来源"};
        for (const auto &item : snapshot.updates)
            if (sourceMatches(item.aur))
                rows.append({item.name, item.currentVersion, item.newVersion, packageSource(item.aur)});
    } else {
        headers = {"包名", "版本", "来源", "已安装", "描述"};
        for (const auto &item : searchResults)
            if (sourceMatches(item.aur))
                rows.append({item.name, item.version, packageSource(item.aur, item.repository),
                             item.installed ? "已安装" : "—", item.description});
        stretch = 4;
    }
    table->setSortingEnabled(false);
    ui::fillTable(table, headers, rows, stretch);
}

void Packages::updateStatus() {
    QString text;
    const QString filterName = sourceFilterName();
    auto filterNote = [&](int total) {
        if (filterName.isEmpty())
            return QString();
        int shown = 0;
        if (currentTab == 0) {
            for (const auto &item : snapshot.installed)
                shown += sourceMatches(item.aur) ? 1 : 0;
        } else if (currentTab == 1) {
            for (const auto &item : snapshot.updates)
                shown += sourceMatches(item.aur) ? 1 : 0;
        } else {
            for (const auto &item : searchResults)
                shown += sourceMatches(item.aur) ? 1 : 0;
        }
        return QString(" · 来源分类：%1（%2/%3）").arg(filterName).arg(shown).arg(total);
    };
    if (currentTab == 0) {
        if (loading)
            text = "正在读取已安装包和可更新包…";
        else if (!snapshotLoaded)
            text = "点击「刷新列表」读取已安装包和可更新包（只读，不会自动刷新包数据库）。";
        else if (!snapshot.installedError.isEmpty())
            text = "读取已安装包失败：" + snapshot.installedError;
        else {
            int aur = 0;
            for (const auto &item : snapshot.installed)
                aur += item.aur ? 1 : 0;
            text = QString("已安装 %1 个包").arg(snapshot.installed.size());
            if (aur)
                text += QString(" · AUR %1 个").arg(aur);
            text += filterNote(snapshot.installed.size());
            if (!snapshot.updatesError.isEmpty())
                text += " · 更新检查失败：" + snapshot.updatesError;
        }
    } else if (currentTab == 1) {
        if (loading)
            text = "正在读取已安装包和可更新包…";
        else if (!snapshotLoaded)
            text = "点击「刷新列表」检查可更新包（只读，不会自动刷新包数据库）。";
        else if (!snapshot.updatesError.isEmpty())
            text = "检查更新失败：" + snapshot.updatesError;
        else if (snapshot.updates.isEmpty())
            text = "可更新 0 个包 · 当前已是最新";
        else {
            int aur = 0;
            for (const auto &item : snapshot.updates)
                aur += item.aur ? 1 : 0;
            text = QString("可更新 %1 个包").arg(snapshot.updates.size());
            if (aur)
                text += QString(" · AUR %1 个").arg(aur);
            text += filterNote(snapshot.updates.size());
        }
    } else if (searching) {
        text = "正在搜索官方仓库和 AUR…";
    } else if (!searchError.isEmpty()) {
        text = "搜索失败：" + searchError;
    } else if (searchDone) {
        if (searchResults.isEmpty())
            text = QString("没有找到匹配「%1」的包（已搜索官方仓库和 AUR）").arg(searchQuery);
        else
            text = QString("找到 %1 个结果 · 来源包含官方仓库和 AUR").arg(searchResults.size()) +
                   filterNote(searchResults.size());
    } else {
        text = "搜索同时查询官方仓库和 AUR；安装前会显示完整命令并默认取消。";
    }
    statusLabel->setText(text);
    statusLabel->setToolTip(text);
}
void Packages::updateActions() {
    const int selected =
        table && table->selectionModel() ? int(table->selectionModel()->selectedRows().size()) : 0;
    const bool busy = terminal && terminal->running();
    uninstallButton->setEnabled(currentTab == 0 && selected > 0 && !busy);
    upgradeButton->setEnabled(currentTab == 1 && selected > 0 && !busy);
    installButton->setEnabled(currentTab == 2 && selected > 0 && !busy);
    searchButton->setEnabled(currentTab == 2 && !searching && !searchInput->text().trimmed().isEmpty());
    refreshButton->setEnabled(!loading);
    upgradeSystemButton->setEnabled(!busy);
    upgradeAurButton->setEnabled(!busy);
    refreshDbButton->setEnabled(!busy);
    cleanCacheButton->setEnabled(!busy);
    interruptButton->setEnabled(busy);
}

bool Packages::confirmCommand(const QString &title, const QString &detail, const QString &yesText,
                              const QStringList &command) {
    if (command.isEmpty())
        return false;
    const auto commandLine = packageCommandText(command);
    QMessageBox box(QMessageBox::Question, title, "", QMessageBox::Yes | QMessageBox::Cancel, this);
    box.setTextFormat(Qt::PlainText);
    box.setText(detail + "\n\n" + commandLine);
    box.setInformativeText(
        "命令将在此页下方的内嵌 PTY 终端中运行。可能需要在终端中输入 sudo 密码或确认 yay / PKGBUILD 提示。");
    box.setDefaultButton(QMessageBox::Cancel);
    if (auto *yes = box.button(QMessageBox::Yes))
        yes->setText(yesText);
    return box.exec() == QMessageBox::Yes;
}

void Packages::requestPackages(PackageAction action, const QString &title, const QString &detail,
                               const QString &yesText) {
    if (currentTab == 0 && action != PackageAction::Remove)
        return;
    if (currentTab == 1 && action != PackageAction::Upgrade)
        return;
    if (currentTab == 2 && action != PackageAction::Install)
        return;
    const auto names = selectedPackages();
    const auto command = packageCommand(action, names);
    if (command.isEmpty()) {
        statusLabel->setText("请先选择有效的包。");
        return;
    }
    if (confirmCommand(title, detail, yesText, command))
        runAction(command);
}

void Packages::runAction(const QStringList &command) {
    if (command.isEmpty())
        return;
    if (terminal->running()) {
        QMessageBox::information(this, "终端正忙",
                                 "内嵌终端中已有命令正在运行，请等待结束或在终端中按 Ctrl+C。");
        return;
    }
    const auto actual = commandWrap ? commandWrap(command) : command;
    if (actual.isEmpty())
        return;
    QString error;
    if (!terminal->start(actual, &error)) {
        QMessageBox::warning(this, "无法启动内嵌终端", error.isEmpty() ? terminal->errorString() : error);
        return;
    }
    terminalStatus->setText("运行中");
    terminalStatus->setStyleSheet("color:" + ui::tint(3).name() + ";");
    terminalStatus->setToolTip(packageCommandText(command));
    updateActions();
    terminal->setFocus(Qt::OtherFocusReason);
}
