#include "processes.h"
#include <unistd.h>
#include <sched.h>

namespace {
constexpr int compactCardWidth = 392, expandedCardWidth = 480;
QString executablePath(const Task &p) {
    auto path = QFileInfo(QString("/proc/%1/exe").arg(p.pid)).readSymLink();
    return path.isEmpty() ? QString("路径不可用") : path;
}
QString commandLine(const Task &p) {
    QFile file(QString("/proc/%1/cmdline").arg(p.pid));
    if (!file.open(QIODevice::ReadOnly))
        return "—";
    QStringList args;
    for (const auto &arg : file.readAll().split('\0'))
        if (!arg.isEmpty())
            args << QString::fromLocal8Bit(arg);
    return args.isEmpty() ? QString("—") : args.join(' ');
}
QString startedAt(const Task &p, const Sample &s) {
    if (p.start <= 0 || s.time <= 0 || s.uptime <= 0)
        return "—";
    const double age = s.uptime - p.start / double(sysconf(_SC_CLK_TCK));
    if (age < 0 || age > 200 * 365 * 86400.)
        return "—";
    return QDateTime::fromMSecsSinceEpoch(s.time - qint64(age * 1000.0)).toString("yyyy-MM-dd HH:mm:ss");
}
} // namespace

QVariant TaskModel::headerData(int i, Qt::Orientation o, int role) const {
    static const QStringList titles = {"进程名称", "状态", "PID",      "用户",
                                       "CPU",      "内存", "磁盘读取", "磁盘写入"};
    if (o == Qt::Horizontal && role == Qt::DisplayRole)
        return titles.value(i);
    if (o == Qt::Horizontal && role == Qt::TextAlignmentRole)
        return int(Qt::AlignVCenter | (i >= 4 ? Qt::AlignRight : Qt::AlignLeft));
    if (role == Qt::ToolTipRole && i == 4)
        return "占整机 CPU 的比例，所有逻辑 CPU 合计为 100%";
    if (role == Qt::ToolTipRole && i == 5)
        return "常驻内存（RSS），可能在进程间共享";
    return {};
}
QVariant TaskModel::data(const QModelIndex &idx, int role) const {
    if (!idx.isValid())
        return {};
    const auto &p = rows.at(idx.row()).task;
    if (role == Qt::ToolTipRole)
        return Qt::convertFromPlainText(p.name + QString("  ·  PID %1  ·  PPID %2\n%3 个线程  ·  Nice %4")
                                                     .arg(p.pid)
                                                     .arg(p.ppid)
                                                     .arg(p.threads)
                                                     .arg(p.nice));
    if (role != Qt::DisplayRole)
        return {};
    switch (idx.column()) {
    case 0:
        return p.name;
    case 1:
        return statusText(p.state);
    case 2:
        return p.pid;
    case 3:
        return p.user;
    case 4:
        return percent(p.cpu);
    case 5:
        return sizeText(p.rss);
    case 6:
        return sizeText(p.input, true);
    default:
        return sizeText(p.output, true);
    }
}
void TaskModel::rebuild(const QList<Task> &tasks) {
    QList<Task> sorted;
    for (const auto &p : tasks) {
        if (mode == 1 && p.uid != getuid())
            continue;
        if (!filter.isEmpty() && !p.name.contains(filter, Qt::CaseInsensitive) &&
            !p.user.contains(filter, Qt::CaseInsensitive) && !QString::number(p.pid).contains(filter))
            continue;
        sorted << p;
    }
    std::sort(sorted.begin(), sorted.end(), [this](const Task &a, const Task &b) {
        auto cmp = [this](const auto &a, const auto &b) { return a == b ? 0 : ((a < b) != desc ? -1 : 1); };
        int result = 0;
        switch (key) {
        case 0:
            result = cmp(a.name, b.name);
            break;
        case 1:
            result = cmp(a.state, b.state);
            break;
        case 2:
            result = cmp(a.pid, b.pid);
            break;
        case 3:
            result = cmp(a.user, b.user);
            break;
        case 4:
            result = cmp(a.cpu, b.cpu);
            break;
        case 5:
            result = cmp(a.rss, b.rss);
            break;
        case 6:
            result = cmp(a.input, b.input);
            break;
        case 7:
            result = cmp(a.output, b.output);
            break;
        }
        if (result)
            return result < 0;
        return a.rss == b.rss ? a.pid < b.pid : a.rss > b.rss;
    });
    beginResetModel();
    rows.clear();
    if (mode != 2 || !filter.isEmpty())
        for (const auto &p : sorted)
            rows.append({p, 0, false});
    else {
        QHash<int, QList<Task>> children;
        QSet<int> ids, visited;
        for (auto &p : sorted) {
            ids.insert(p.pid);
            children[p.ppid] << p;
        }
        std::function<void(const Task &, int)> add = [&](const Task &t, int depth) {
            if (visited.contains(t.pid))
                return;
            visited.insert(t.pid);
            rows.append({t, qMin(8, depth), children.contains(t.pid)});
            if (folded.contains(t.id()))
                return;
            for (const auto &c : children.value(t.pid))
                add(c, depth + 1);
        };
        for (const auto &p : sorted)
            if (!ids.contains(p.ppid))
                add(p, 0);
    }
    endResetModel();
}

class TaskDelegate : public QStyledItemDelegate {
  public:
    using QStyledItemDelegate::QStyledItemDelegate;
    void paint(QPainter *p, const QStyleOptionViewItem &opt, const QModelIndex &idx) const override {
        const auto m = static_cast<const TaskModel *>(idx.model());
        const auto &row = m->rows.at(idx.row());
        const auto &task = row.task;
        int i = idx.column();
        auto r = opt.rect;
        p->save();
        p->setClipRect(r);
        p->setRenderHint(QPainter::Antialiasing);
        QColor fg = ui::text();
        auto bg = ui::surface();
        if (opt.state & QStyle::State_Selected)
            bg = ui::dark ? "#263f64" : "#e1edff";
        else if (opt.state & QStyle::State_MouseOver)
            bg = ui::dark ? "#263041" : "#f3f7ff";
        p->fillRect(r, bg);
        if (i == 4 || i == 5) {
            double usage = i == 4 ? task.cpu / 12. : task.rss / (1024. * 1024 * 900);
            p->fillRect(r,
                        ui::alpha(ui::tint(i - 4), (m->key == i ? 10 : 0) + qBound(0, int(usage * 62), 64)));
        }
        p->setPen(ui::alpha(ui::line(), 145));
        p->drawLine(r.bottomLeft(), r.bottomRight());
        auto content = r.adjusted(i == 0 ? 13 : 9, 0, -9, 0);
        int cy = r.center().y();
        if (i == 0) {
            if (m->mode == 2 && m->filter.isEmpty()) {
                content.setLeft(content.left() + row.depth * 16);
                if (row.branch)
                    ui::icon(m->folded.contains(task.id()) ? "right" : "down")
                        .paint(p, content.left(), cy - 7, 14, 14);
                content.setLeft(content.left() + 20);
            }
            ui::appIcon(task.name).paint(p, content.left() + 2, cy - 10, 21, 21);
            content.setLeft(content.left() + 33);
        } else if (i == 1) {
            fg = task.state == 'R' ? ui::tint(3) : task.state == 'T' ? ui::tint(2) : ui::muted();
            p->setBrush(ui::alpha(fg, task.state == 'S' || task.state == 'I' ? 115 : 240));
            p->setPen(Qt::NoPen);
            p->drawEllipse(content.left(), cy - 3, 6, 6);
            content.setLeft(content.left() + 13);
        } else if (i == 2 || i == 3 || (i >= 6 && idx.data().toString().startsWith("0 ")))
            fg = ui::muted();
        p->setFont(ui::font(13, i == 0 || i == m->key ? 500 : 400));
        p->setPen(fg);
        auto name = idx.data().toString();
        p->drawText(content, Qt::AlignVCenter | (i >= 4 ? Qt::AlignRight : Qt::AlignLeft),
                    p->fontMetrics().elidedText(name, Qt::ElideRight, content.width()));
        p->restore();
    }
};

Processes::Processes() {
    setObjectName("panel");
    auto layout = ui::column(this, 0);
    layout->setContentsMargins(1, 1, 1, 9);
    auto toolbar = ui::row();
    toolbar->setContentsMargins(13, 12, 13, 12);
    layout->addLayout(toolbar);
    auto group = new QButtonGroup(this);
    group->setObjectName("modes");
    auto segment = new QFrame;
    segment->setObjectName("segment");
    auto modes = ui::row(segment, 2);
    modes->setContentsMargins(2, 2, 2, 2);
    QStringList labels = {"全部进程", "我的进程", "进程树"};
    for (int i = 0; i < labels.size(); ++i) {
        auto b = ui::button(labels[i], {}, "tab");
        b->setCheckable(true);
        b->setChecked(!i);
        group->addButton(b, i);
        modes->addWidget(b);
    }
    toolbar->addWidget(segment);
    toolbar->addStretch();
    detail = ui::button("查看详情", "info");
    detail->setObjectName("detail");
    detail->setToolTip("在右下角展开所选进程的完整详情");
    locate = ui::button("定位", "locate");
    locate->setObjectName("locate");
    locate->setToolTip("用十字光标点击一个窗口，打开所属进程详情；Esc 取消。选择时暂时隐藏 Nyamonitor。");
    end = ui::button("结束任务", "end", "danger");
    toolbar->addWidget(locate);
    toolbar->addWidget(detail);
    toolbar->addWidget(end);
    model = new TaskModel(this);
    view = new QTableView;
    view->setObjectName("tasks");
    view->setModel(model);
    view->setItemDelegate(new TaskDelegate(view));
    view->setSelectionBehavior(QAbstractItemView::SelectRows);
    view->setSelectionMode(QAbstractItemView::ExtendedSelection);
    view->setShowGrid(false);
    view->setMouseTracking(true);
    view->verticalHeader()->hide();
    view->verticalHeader()->setDefaultSectionSize(40);
    view->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    view->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    auto h = view->horizontalHeader();
    h->setSectionsClickable(true);
    h->setSortIndicatorShown(true);
    h->setSortIndicator(4, Qt::DescendingOrder);
    h->setMinimumSectionSize(68);
    h->setSectionResizeMode(0, QHeaderView::Stretch);
    h->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    layout->addWidget(view, 1);
    empty = ui::label("没有匹配的进程", "desc");
    empty->setAlignment(Qt::AlignCenter);
    layout->addWidget(empty, 1);
    empty->hide();

    auto cLabel = [](const QString &text, const QString &name, const QString &role) {
        auto l = ui::label(text, name);
        l->setProperty("role", role);
        return l;
    };
    card = new QFrame(this);
    card->setObjectName("processCard");
    card->setVisible(false);
    auto shadow = new QGraphicsDropShadowEffect(card);
    shadow->setBlurRadius(26);
    shadow->setOffset(0, 6);
    shadow->setColor(QColor(0, 0, 0, 90));
    card->setGraphicsEffect(shadow);
    auto cardLayout = ui::column(card, 6);
    cardLayout->setContentsMargins(14, 10, 14, 10);
    auto cardHead = ui::row(nullptr, 10);
    cardIcon = cLabel("", "cardIcon", "plain");
    cardIcon->setFixedSize(34, 34);
    cardIcon->setAlignment(Qt::AlignCenter);
    cardHead->addWidget(cardIcon, 0, Qt::AlignTop);
    auto cardTitle = ui::column(nullptr, 2);
    cardName = cLabel("", "cardName", "cardTitle");
    cardName->setWordWrap(true);
    cardName->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    cardMeta = cLabel("", "cardMeta", "cardMetric");
    cardMeta->setWordWrap(true);
    cardTitle->addWidget(cardName);
    cardTitle->addWidget(cardMeta);
    cardHead->addLayout(cardTitle, 1);
    cardState = cLabel("", "cardState", "cardBadge");
    cardState->setAlignment(Qt::AlignCenter);
    cardClose = ui::button("×", {}, "cardClose");
    cardClose->setObjectName("cardClose");
    cardClose->setFixedSize(24, 24);
    cardClose->setToolTip("关闭进程详情卡片并取消选择");
    cardClose->setAccessibleName("关闭进程详情");
    cardClose->setAccessibleDescription("隐藏右下角进程详情卡片并清除当前进程选择");
    cardHead->addWidget(cardState, 0, Qt::AlignTop);
    cardHead->addWidget(cardClose, 0, Qt::AlignTop);
    cardLayout->addLayout(cardHead);

    auto metrics = new QGridLayout;
    metrics->setContentsMargins(0, 0, 0, 0);
    metrics->setHorizontalSpacing(18);
    metrics->setVerticalSpacing(5);
    auto metricCell = [&](const QString &title, const QString &name, QLabel *&value, int row, int col) {
        auto line = ui::row();
        line->addWidget(cLabel(title, {}, "cardMetric"));
        line->addStretch();
        value = cLabel("—", name, "cardValue");
        value->setTextInteractionFlags(Qt::TextSelectableByMouse);
        line->addWidget(value);
        metrics->addLayout(line, row, col);
    };
    auto barCell = [&](const QString &title, const QString &name, QLabel *&value, QProgressBar *&bar,
                       int col) {
        auto box = new QVBoxLayout;
        box->setSpacing(3);
        auto top = ui::row();
        top->addWidget(cLabel(title, {}, "cardMetric"));
        top->addStretch();
        value = cLabel("—", name, "cardValue");
        value->setTextInteractionFlags(Qt::TextSelectableByMouse);
        top->addWidget(value);
        box->addLayout(top);
        bar = new QProgressBar;
        bar->setObjectName(name + "Bar");
        bar->setProperty("role", "cardBar");
        bar->setRange(0, 1000);
        bar->setValue(0);
        bar->setTextVisible(false);
        bar->setFixedHeight(5);
        box->addWidget(bar);
        metrics->addLayout(box, 0, col);
    };
    barCell("CPU 占用", "cardCpu", cardCpu, cardCpuBar, 0);
    barCell("内存", "cardMemory", cardMemory, cardMemoryBar, 1);
    metricCell("磁盘读取", "cardDiskRead", cardDiskRead, 1, 0);
    metricCell("磁盘写入", "cardDiskWrite", cardDiskWrite, 1, 1);
    metricCell("线程", "cardThreads", cardThreads, 2, 0);
    metricCell("Nice", "cardNice", cardNice, 2, 1);
    metrics->setColumnStretch(0, 1);
    metrics->setColumnStretch(1, 1);
    cardLayout->addLayout(metrics);

    auto pathBox = new QVBoxLayout;
    pathBox->setSpacing(2);
    pathBox->addWidget(cLabel("可执行文件", {}, "cardMetric"));
    cardPath = cLabel("—", "cardPath", "cardPath");
    cardPath->setWordWrap(true);
    cardPath->setTextInteractionFlags(Qt::TextSelectableByMouse);
    pathBox->addWidget(cardPath);
    cardLayout->addLayout(pathBox);

    cardMoreScroll = new QScrollArea;
    cardMoreScroll->setObjectName("cardScroll");
    cardMoreScroll->setWidgetResizable(true);
    cardMoreScroll->setFrameShape(QFrame::NoFrame);
    cardMoreScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    cardMoreScroll->setStyleSheet(
        "QScrollArea#cardScroll, QScrollArea#cardScroll > QWidget > QWidget {background:transparent;}");
    cardMoreScroll->viewport()->setAutoFillBackground(false);
    cardMore = new QWidget;
    cardMore->setObjectName("cardMore");
    cardMore->setAutoFillBackground(false);
    auto more = ui::column(cardMore, 7);
    more->setContentsMargins(0, 2, 4, 0);
    auto separator = new QFrame;
    separator->setObjectName("cardSeparator");
    separator->setFixedHeight(1);
    more->addWidget(separator);
    auto moreGrid = new QGridLayout;
    moreGrid->setContentsMargins(0, 0, 0, 0);
    moreGrid->setHorizontalSpacing(12);
    moreGrid->setVerticalSpacing(6);
    auto infoCell = [&](const QString &title, const QString &name, QLabel *&value, int row, int col) {
        auto box = new QVBoxLayout;
        box->setSpacing(1);
        box->addWidget(cLabel(title, {}, "cardMetric"));
        value = cLabel("—", name, "cardValue");
        value->setWordWrap(true);
        value->setTextInteractionFlags(Qt::TextSelectableByMouse);
        box->addWidget(value);
        moreGrid->addLayout(box, row, col);
    };
    infoCell("父进程", "cardPpid", cardPpid, 0, 0);
    infoCell("启动时间", "cardStarted", cardStarted, 0, 1);
    moreGrid->setColumnStretch(0, 1);
    moreGrid->setColumnStretch(1, 1);
    more->addLayout(moreGrid);
    auto cmdBox = new QVBoxLayout;
    cmdBox->setSpacing(2);
    cmdBox->addWidget(cLabel("命令行", {}, "cardMetric"));
    cardCmdline = cLabel("—", "cardCmdline", "cardCmdline");
    cardCmdline->setWordWrap(true);
    cardCmdline->setTextInteractionFlags(Qt::TextSelectableByMouse);
    cmdBox->addWidget(cardCmdline);
    more->addLayout(cmdBox);
    cardFilesTitle = cLabel("打开的文件与目录", "cardFilesTitle", "cardSection");
    more->addWidget(cardFilesTitle);
    cardFiles = new QListWidget;
    cardFiles->setObjectName("cardFiles");
    cardFiles->setSelectionMode(QAbstractItemView::NoSelection);
    cardFiles->setFocusPolicy(Qt::NoFocus);
    cardFiles->setTextElideMode(Qt::ElideMiddle);
    cardFiles->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    cardFiles->setFixedHeight(112);
    more->addWidget(cardFiles);
    cardMoreScroll->setWidget(cardMore);
    cardMoreScroll->hide();
    cardLayout->addWidget(cardMoreScroll);

    auto cardFooter = ui::row();
    cardFooter->addStretch();
    cardEnd = ui::button("结束任务", "end", "danger");
    cardEnd->setObjectName("cardEnd");
    cardFooter->addWidget(cardEnd);
    cardLayout->addLayout(cardFooter);

    connect(cardEnd, &QPushButton::clicked, this, [this] {
        auto list = selected();
        if (list.size() == 1 && cardTask.pid > 0 && list.first().id() == cardTask.id())
            perform(Action::Terminate, list);
    });
    connect(cardClose, &QPushButton::clicked, this, [this] {
        view->clearSelection();
        view->selectionModel()->clearCurrentIndex();
    });
    cardLayout->activate();
    connect(h, &QHeaderView::sortIndicatorChanged, this, [this](int i, Qt::SortOrder order) {
        model->key = i;
        model->desc = order == Qt::DescendingOrder;
        rebuild();
    });
    connect(group, &QButtonGroup::idClicked, this, [this](int i) {
        model->mode = i;
        view->scrollToTop();
        rebuild();
    });
    connect(view->selectionModel(), &QItemSelectionModel::selectionChanged, this, [this] { selection(); });
    connect(detail, &QPushButton::clicked, this, [this] {
        if (selected().size() == 1)
            toggleCardExpanded();
    });
    connect(locate, &QPushButton::clicked, this, [this] {
        if (locateAction)
            locateAction();
    });
    connect(end, &QPushButton::clicked, this, [this] { perform(Action::Terminate, selected()); });
    connect(view, &QTableView::doubleClicked, this, [this](const QModelIndex &i) {
        if (!i.isValid() || i.row() >= model->rows.size())
            return;
        const auto task = model->rows.at(i.row()).task;
        auto list = selected();
        if (list.size() != 1 || list.first().id() != task.id()) {
            view->selectRow(i.row());
            list = selected();
            if (list.size() != 1 || list.first().id() != task.id())
                return;
        }
        toggleCardExpanded();
    });
    view->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(view, &QWidget::customContextMenuRequested, this, &Processes::menu);
    view->viewport()->installEventFilter(this);
    selection();
}
QList<Task> Processes::selected() const {
    QList<Task> list;
    for (auto idx : view->selectionModel()->selectedRows())
        if (idx.row() < model->rows.size())
            list << model->rows.at(idx.row()).task;
    return list;
}
void Processes::rebuild() {
    QSet<Identity> ids;
    for (const auto &t : selected())
        ids.insert(t.id());
    auto sm = view->selectionModel();
    QSignalBlocker lock(sm);
    int scroll = view->verticalScrollBar()->value();
    model->rebuild(latest.tasks);
    QItemSelection keep;
    for (int i = 0; i < model->rows.size(); ++i)
        if (ids.contains(model->rows.at(i).task.id()))
            keep.select(model->index(i, 0), model->index(i, 7));
    sm->select(keep, QItemSelectionModel::ClearAndSelect);
    view->verticalScrollBar()->setValue(scroll);
    empty->setVisible(model->rows.isEmpty());
    view->setVisible(!model->rows.isEmpty());
    selection();
}
void Processes::search(QString filter) {
    model->filter = filter.trimmed();
    view->scrollToTop();
    rebuild();
}
bool Processes::reveal(int pid) {
    findChild<QButtonGroup *>("modes")->button(0)->click();
    for (int i = 0; i < model->rows.size(); ++i) {
        if (model->rows.at(i).task.pid != pid)
            continue;
        view->selectRow(i);
        view->scrollTo(model->index(i, 0), QAbstractItemView::PositionAtCenter);
        view->setFocus();
        return true;
    }
    return false;
}
void Processes::inspectPid(int pid) {
    auto now = taskByPid(pid);
    if (!now) {
        if (notify)
            notify("进程已结束");
        return;
    }
    if (!reveal(pid)) {
        if (notify)
            notify("当前采样中没有该进程");
        return;
    }
    auto list = selected();
    if (list.size() != 1 || list.first().id() != now->id()) {
        if (notify)
            notify("当前采样中没有该进程");
        return;
    }
    setCardExpanded(true);
}
void Processes::setLocating(bool on) {
    locate->setEnabled(!on);
    locate->setToolTip(
        on ? "正在选择窗口…"
           : "用十字光标点击一个窗口，打开所属进程详情；Esc 取消。选择时暂时隐藏 Nyamonitor。");
}
void Processes::fitColumns(int width) {
    int size = width < 835 ? 0 : width < 970 ? 1 : 2;
    if (size == widthClass)
        return;
    widthClass = size;
    static constexpr int widths[][8] = {{0, 84, 72, 72, 70, 91, 98, 98},
                                        {0, 88, 76, 80, 77, 93, 101, 101},
                                        {0, 98, 84, 102, 90, 108, 120, 120}};
    view->setColumnHidden(3, size == 0);
    for (int i = 1; i < 8; ++i)
        view->setColumnWidth(i, widths[size][i]);
}
void Processes::accept(const Sample &s) {
    const bool tracked = cardTask.pid > 0;
    const Identity shown = cardTask.id();
    latest = s;
    const bool present =
        !tracked || std::ranges::any_of(s.tasks, [&](const Task &t) { return t.id() == shown; });
    rebuild();
    if (tracked && !present) {
        auto live = taskByPid(shown.first);
        if ((!live || live->id() != shown) && notify)
            notify("所选进程已结束");
    }
}
void Processes::selection() {
    auto list = selected();
    detail->setEnabled(list.size() == 1);
    end->setEnabled(!list.empty() && std::ranges::all_of(list, &Task::manageable));
    end->setToolTip(end->isEnabled() ? "向选中进程发送 SIGTERM" : "请选择当前用户的普通进程");
    if (!card)
        return;
    if (list.size() != 1) {
        cardTask = Task{};
        cardExpanded = false;
        cardMoreScroll->hide();
        card->hide();
        detail->setText("查看详情");
        detail->setToolTip("在右下角展开所选进程的完整详情");
        cardEnd->setEnabled(false);
        cardEnd->setToolTip("仅允许管理本用户的普通进程");
        return;
    }
    const auto p = list.first();
    const bool changed = cardTask.pid != p.pid || cardTask.start != p.start;
    cardTask = p;
    if (changed) {
        cardExpanded = false;
        cardMoreScroll->hide();
    }
    cardMoreScroll->setVisible(cardExpanded);
    detail->setText(cardExpanded ? "收起详情" : "查看详情");
    detail->setToolTip(cardExpanded ? "收起右下角进程详情" : "在右下角展开所选进程的完整详情");
    cardEnd->setEnabled(p.manageable());
    cardEnd->setToolTip(p.manageable() ? "向所选进程发送 SIGTERM；沿用结束任务的确认流程"
                                       : "仅允许管理本用户的普通进程");
    updateCard();
}
void Processes::refreshCardFiles() {
    if (!card || cardTask.pid <= 0)
        return;
    const auto files = openFiles(cardTask);
    cardFilesTitle->setText(QString("打开的文件与目录  ·  %1").arg(files.size()));
    cardFiles->clear();
    if (files.isEmpty()) {
        cardFiles->addItem("没有可读取的文件描述符");
        return;
    }
    for (const auto &path : files) {
        auto item = new QListWidgetItem(path);
        item->setToolTip(path);
        cardFiles->addItem(item);
    }
}
void Processes::updateCard() {
    if (!card)
        return;
    if (cardTask.pid <= 0) {
        card->hide();
        return;
    }
    const auto &p = cardTask;
    cardIcon->setPixmap(ui::appIcon(p.name).pixmap(30, 30));
    cardName->setText(p.name);
    cardName->setToolTip(p.name);
    const qint64 ticks = qMax<long>(1, sysconf(_SC_CLK_TCK));
    const bool uptimeKnown = p.start > 0 && latest.uptime > 0;
    const qint64 elapsed =
        uptimeKnown ? qMax<qint64>(0, qRound64(latest.uptime - p.start / double(ticks))) : -1;
    cardMeta->setText(QString("PID %1  ·  用户 %2  ·  已运行 %3")
                          .arg(p.pid)
                          .arg(p.user.isEmpty() ? "—" : p.user)
                          .arg(elapsed < 0 ? "—" : durationText(elapsed)));
    cardState->setText(statusText(p.state));
    cardCpu->setText(percent(p.cpu));
    cardCpuBar->setValue(p.cpu < 0 ? 0 : qRound(qBound(0.0, p.cpu, 100.0) * 10.0));
    const double memPct = latest.total > 0 ? 100.0 * p.rss / latest.total : -1;
    cardMemory->setText(sizeText(p.rss));
    cardMemory->setToolTip(
        memPct < 0 ? QString("常驻内存（RSS），可能在多个进程间共享")
                   : QString("常驻内存（RSS），占物理内存 %1；可能在多个进程间共享").arg(percent(memPct)));
    cardMemoryBar->setValue(memPct < 0 ? 0 : qRound(qBound(0.0, memPct, 100.0) * 10.0));
    cardDiskRead->setText(sizeText(p.input, true));
    cardDiskWrite->setText(sizeText(p.output, true));
    cardThreads->setText(QString::number(p.threads));
    cardNice->setText(QString::number(p.nice));
    const auto path = executablePath(p);
    cardPath->setText(path);
    cardPath->setToolTip(path);
    cardPpid->setText(QString::number(p.ppid));
    if (p.ppid > 0)
        for (const auto &t : latest.tasks)
            if (t.pid == p.ppid) {
                cardPpid->setText(QString("%1  ·  %2").arg(p.ppid).arg(t.name));
                break;
            }
    cardStarted->setText(startedAt(p, latest));
    cardCmdline->setText(commandLine(p));
    cardCmdline->setToolTip(cardCmdline->text());
    card->setVisible(true);
    card->raise();
    placeCard();
}
void Processes::placeCard() {
    if (!card || cardTask.pid <= 0)
        return;
    const int width =
        qMin(cardExpanded ? expandedCardWidth : compactCardWidth, qMax(220, this->width() - 24));
    card->setFixedWidth(width);
    int top = detail->mapTo(this, QPoint(0, detail->height())).y() + 8;
    if (top < 8 || top > height() / 2)
        top = 8;
    const int side = 14, bottom = 12;
    const int maxHeight = qMax(120, height() - top - bottom);
    cardMoreScroll->setVisible(cardExpanded);
    if (cardExpanded) {
        cardMoreScroll->hide();
        card->layout()->activate();
        const int base = card->layout()->sizeHint().height();
        cardMoreScroll->show();
        cardMore->layout()->activate();
        const int detailHeight = cardMore->sizeHint().height();
        const int available = qMax(36, maxHeight - base);
        const int scrollHeight = qBound(36, detailHeight, available);
        cardMoreScroll->setVerticalScrollBarPolicy(scrollHeight >= detailHeight ? Qt::ScrollBarAlwaysOff
                                                                                : Qt::ScrollBarAsNeeded);
        cardMoreScroll->setFixedHeight(scrollHeight);
        card->layout()->activate();
        card->setFixedHeight(qMin(maxHeight, card->layout()->sizeHint().height()));
    } else {
        cardMoreScroll->hide();
        card->layout()->activate();
        card->setFixedHeight(qMin(maxHeight, card->layout()->sizeHint().height()));
    }
    int x = this->width() - card->width() - side;
    if (x < side)
        x = side;
    int y = this->height() - card->height() - bottom;
    if (y < top)
        y = top;
    card->move(x, y);
}
void Processes::setCardExpanded(bool expanded) {
    if (cardTask.pid <= 0)
        return;
    cardExpanded = expanded;
    cardMoreScroll->setVisible(expanded);
    detail->setText(expanded ? "收起详情" : "查看详情");
    detail->setToolTip(expanded ? "收起右下角进程详情" : "在右下角展开所选进程的完整详情");
    if (expanded)
        refreshCardFiles();
    updateCard();
}
void Processes::toggleCardExpanded() {
    setCardExpanded(!cardExpanded);
}
void Processes::resizeEvent(QResizeEvent *e) {
    QFrame::resizeEvent(e);
    placeCard();
}
bool Processes::eventFilter(QObject *obj, QEvent *e) {
    if (obj == view->viewport() && e->type() == QEvent::Resize)
        fitColumns(static_cast<QResizeEvent *>(e)->size().width());
    if (obj == view->viewport() && e->type() == QEvent::MouseButtonPress && model->mode == 2) {
        auto pos = static_cast<QMouseEvent *>(e)->pos();
        auto idx = view->indexAt(pos);
        if (idx.isValid() && idx.column() == 0) {
            const auto &r = model->rows.at(idx.row());
            int dx = pos.x() - view->visualRect(idx).left() - r.depth * 16;
            if (r.branch && dx >= 8 && dx < 34) {
                auto id = r.task.id();
                if (!model->folded.remove(id))
                    model->folded.insert(id);
                rebuild();
                return true;
            }
        }
    }
    return QFrame::eventFilter(obj, e);
}
void Processes::menu(QPoint pos) {
    auto idx = view->indexAt(pos);
    if (!idx.isValid())
        return;
    if (!view->selectionModel()->isRowSelected(idx.row()))
        view->selectRow(idx.row());
    auto list = selected();
    if (list.isEmpty())
        return;
    auto task = list.first();
    bool single = list.size() == 1;
    bool ok = std::ranges::all_of(list, [](const Task &p) { return p.manageable(); });
    QMenu m;
    m.addAction("查看详情", [this, task] { inspect(task); })->setEnabled(single);
    m.addAction("复制 PID", [list] {
        QStringList ids;
        for (auto &p : list)
            ids << QString::number(p.pid);
        qApp->clipboard()->setText(ids.join(' '));
    });
    m.addSeparator();
    auto add = [&](QString text, Action a, bool on = true) {
        m.addAction(text, [this, a, list] { perform(a, list); })->setEnabled(ok && on);
    };
    add("暂停", Action::Stop);
    add("继续运行", Action::Continue);
    add("调整主线程优先级…", Action::Nice, single);
    add("设置主线程 CPU 亲和性…", Action::Affinity, single);
    m.addSeparator();
    add("结束任务…", Action::Terminate);
    m.exec(view->viewport()->mapToGlobal(pos));
}
void Processes::inspect(Task p) {
    auto now = taskByPid(p.pid);
    if (!now || now->id() != p.id()) {
        if (notify)
            notify("进程已结束");
        return;
    }
    auto list = selected();
    if (list.size() != 1 || list.first().id() != p.id()) {
        if (!reveal(p.pid)) {
            if (notify)
                notify("当前采样中没有该进程");
            return;
        }
        list = selected();
    }
    if (list.size() != 1 || list.first().id() != p.id()) {
        if (notify)
            notify("当前采样中没有该进程");
        return;
    }
    setCardExpanded(true);
}
void Processes::perform(Action action, QList<Task> list) {
    if (list.isEmpty())
        return;
    auto p = list.first();
    QString who = list.size() == 1 ? p.name + " (PID " + QString::number(p.pid) + ")"
                                   : QString("所选的 %1 个进程").arg(list.size());
    int nice = 0;
    QList<int> cores;
    if (action == Action::Nice) {
        bool ok;
        nice = QInputDialog::getInt(this, "主线程优先级",
                                    who + "\nNice 值越大优先级越低。普通用户通常无法调回。", p.nice, p.nice,
                                    19, 1, &ok);
        if (!ok)
            return;
    } else if (action == Action::Affinity) {
        cpu_set_t active;
        CPU_ZERO(&active);
        if (sched_getaffinity(p.pid, sizeof(active), &active) != 0) {
            notify("无法读取 CPU 亲和性");
            return;
        }
        QDialog d(this);
        d.setWindowTitle("主线程 CPU 亲和性");
        auto v = new QVBoxLayout(&d);
        v->addWidget(ui::label(who, "h2"));
        auto grid = new QGridLayout;
        v->addLayout(grid);
        QList<QCheckBox *> checks;
        for (const auto &core : latest.cores) {
            int id = core.id;
            if (id >= CPU_SETSIZE)
                continue;
            auto c = new QCheckBox("CPU " + QString::number(id));
            c->setChecked(CPU_ISSET(id, &active));
            c->setProperty("id", id);
            int n = checks.size();
            grid->addWidget(c, n / 4, n % 4);
            checks << c;
        }
        auto apply = ui::button("应用", {}, "primary");
        v->addWidget(apply);
        connect(apply, &QPushButton::clicked, &d, &QDialog::accept);
        if (!d.exec())
            return;
        for (auto c : checks)
            if (c->isChecked())
                cores << c->property("id").toInt();
    } else if (action != Action::Continue) {
        bool ending = action == Action::Terminate;
        QMessageBox ask(QMessageBox::Warning, ending ? "结束任务" : "暂停任务", "",
                        QMessageBox::Yes | QMessageBox::Cancel, this);
        ask.setTextFormat(Qt::PlainText);
        ask.setText((ending ? "向以下进程发送结束请求（SIGTERM）？\n" : "暂停以下进程？\n") + who);
        QStringList names;
        for (auto &t : list)
            names << t.name + "   PID " + QString::number(t.pid);
        if (list.size() > 1)
            ask.setDetailedText(names.join('\n'));
        ask.setInformativeText(ending ? "未保存的工作可能丢失。" : "暂停后，右键选择“继续运行”可恢复。");
        ask.setDefaultButton(QMessageBox::Cancel);
        if (ask.exec() != QMessageBox::Yes)
            return;
    }
    QStringList failures;
    for (const auto &task : list) {
        auto err = act(task, action, nice, cores);
        if (!err.isEmpty())
            failures << task.name + "：" + err;
    }
    if (!failures.isEmpty())
        QMessageBox::warning(this, "操作未完全成功", failures.join('\n'));
    else
        notify(action == Action::Terminate ? "已发送结束请求" : "进程设置已应用");
    refresh();
}
