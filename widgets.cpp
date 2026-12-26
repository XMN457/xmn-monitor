#include "widgets.h"
#include <QSvgRenderer>

namespace ui {
bool dark = false;
QColor text() {
    return dark ? "#edf1fb" : "#172238";
}
QColor muted() {
    return dark ? "#a5b0c5" : "#647189";
}
QColor line() {
    return dark ? "#303b4d" : "#e3e8f0";
}
QColor surface() {
    return dark ? "#1c2432" : "#ffffff";
}
QColor tint(int i) {
    static const QColor light[] = {"#316cf4", "#8a55e2", "#da821d", "#009e93", "#df577e"};
    static const QColor night[] = {"#78a4ff", "#b58af9", "#ffbb69", "#4ccec3", "#fe88a7"};
    return dark ? night[i] : light[i];
}
QColor alpha(QColor c, int a) {
    c.setAlpha(a);
    return c;
}
QFont font(int px, int weight) {
    QFont f = qApp->font();
    f.setPixelSize(px);
    f.setWeight(QFont::Weight(weight));
    return f;
}
QString value(int index, double n) {
    return index == 2 || index == 3 ? sizeText(n, true) : percent(n);
}
QString clock(qint64 ms) {
    return QDateTime::fromMSecsSinceEpoch(ms).toString("HH:mm:ss");
}
QIcon icon(const QString &name, QColor color, int size) {
    static const QHash<QString, QString> paths = {
        {"list", "M4 5h16v14H4zM4 10h16M4 14.5h16M10 10v9"},
        {"activity", "M2 12h5l3-9 5 18 3-9h4"},
        {"history", "M3 11a9 9 0 1 1 1 6M3 4v7h6M12 7v6l3 2"},
        {"service", "M5 3h14l2 3v4H3V6zM4 14h16l1 3v4H3v-4zM7 7h1M7 18h1"},
        {"power", "M12 2v9M6 5a9 9 0 1 0 12 0"},
        {"link", "M9 14l6-5M10 7l2-2a5 5 0 1 1 7 7l-2 2M7 10l-2 2a5 5 0 1 0 7 7l2-2"},
        {"folder", "M3 5h7l2 3h9v11H3zM3 11h18"},
        {"package", "M3 7l9-4 9 4v10l-9 4-9-4zM3 7l9 4 9-4M12 11v10"},
        {"settings",
         "M3 7h4m4 0h10M3 17h10m4 0h4M7 7a2 2 0 1 0 4 0 2 2 0 1 0-4 0M13 17a2 2 0 1 0 4 0 2 2 0 1 0-4 0"},
        {"cpu", "M5 5h14v14H5zM9 9h6v6H9zM9 2v3m6-3v3M9 19v3m6-3v3M2 9h3m-3 6h3M19 9h3m-3 6h3"},
        {"ram", "M2 6h20v12H2zM2 14h20M7 9v2m5-2v2m5-2v2M6 16v2m4-2v2m4-2v2m4-2v2"},
        {"disk", "M3 14l3-9h12l3 9v5H3zM3 13h18M7 16h1m3 0h1"},
        {"network", "M7 20V4L3 8m4-4 4 4M17 4v16l4-4m-4 4-4-4"},
        {"gpu", "M3 5h18v13H3zM8 21h8m-4-3v3M6 13l3-3 3 3 5-5"},
        {"plus", "M5 12h14M12 5v14"},
        {"pause", "M8 5v14M16 5v14"},
        {"play", "M7 4l12 8-12 8z"},
        {"end", "M8 4h8l5 5v6l-5 5H8l-5-5V9zM9 9l6 6m0-6-6 6"},
        {"info", "M3 12a9 9 0 1 0 18 0 9 9 0 1 0-18 0M12 11v5m0-9v.3"},
        {"search", "M3 10a7 7 0 1 0 14 0 7 7 0 1 0-14 0M15 15l6 6"},
        {"refresh", "M20 10a8 8 0 0 0-14-4L3 9m0-6v6h6m-5 5a8 8 0 0 0 14 4l3-3m0 6v-6h-6"},
        {"tree", "M4 3h6v5H4zM14 11h6v4h-6zM14 18h6v4h-6zM7 8v12h7M7 13h7"},
        {"user", "M8 7a4 4 0 1 0 8 0 4 4 0 1 0-8 0M4 21v-2c0-7 16-7 16 0v2"},
        {"down", "M6 9l6 6 6-6"},
        {"right", "M9 6l6 6-6 6"},
        {"copy", "M9 9h11v12H9zM5 15H3V3h11v2"},
        {"locate",
         "M12 2v4m0 12v4M2 12h4m12 0h4M12 3a9 9 0 1 0 0 18 9 9 0 0 0 0-18M12 8a4 4 0 1 0 0 8 4 4 0 0 0 0-8"},
        {"delete", "M4 7h16M9 7V4h6v3M6 7l1 13h10l1-13M10 11v5m4-5v5"}};
    if (!color.isValid())
        color = muted();
    static QHash<QString, QIcon> cache;
    auto key = name + color.name() + QString::number(size);
    if (cache.contains(key))
        return cache.value(key);
    auto svg =
        QString("<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24'><path d='%1' fill='none' "
                "stroke='%2' stroke-width='1.85' stroke-linecap='round' stroke-linejoin='round'/></svg>")
            .arg(paths.value(name), color.name());
    QPixmap image(size * 2, size * 2);
    image.fill(Qt::transparent);
    QPainter p(&image);
    QSvgRenderer(svg.toUtf8()).render(&p);
    p.end();
    image.setDevicePixelRatio(2);
    return cache[key] = QIcon(image);
}
QIcon appIcon(const QString &name) {
    static QHash<QString, QIcon> cache;
    if (cache.contains(name))
        return cache.value(name);
    static const QMap<QString, QString> aliases = {{"kwin_wayland", "preferences-system-windows"},
                                                   {"plasmashell", "plasma"},
                                                   {"Web Content", "firefox"},
                                                   {"Isolated Web Co", "firefox"},
                                                   {"systemd", "preferences-system"},
                                                   {"python3", "text-x-python"},
                                                   {"chrome", "google-chrome"},
                                                   {"Xwayland", "video-display"},
                                                   {"java", "java"}};
    QIcon result = QIcon::fromTheme(aliases.value(name, name.toLower()));
    if (name == "xmn-monitor")
        result = qApp->windowIcon();
    if (result.isNull()) {
        QPixmap pic(48, 48);
        pic.fill(Qt::transparent);
        QPainter p(&pic);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor::fromHsv((name.isEmpty() ? 1 : name[0].unicode() * 47 + name.size() * 37) % 360,
                                   132, 192));
        p.drawRoundedRect(pic.rect(), 12, 12);
        p.setFont(font(27, 600));
        p.setPen(Qt::white);
        p.drawText(pic.rect(), Qt::AlignCenter, name.left(1).toUpper());
        p.end();
        pic.setDevicePixelRatio(2);
        result = QIcon(pic);
    }
    if (cache.size() > 1024)
        cache.clear();
    return cache[name] = result;
}
QLabel *label(const QString &text, const QString &id) {
    auto l = new QLabel(text);
    l->setTextFormat(Qt::PlainText);
    l->setObjectName(id);
    return l;
}
QPushButton *button(const QString &text, const QString &symbol, const QString &id) {
    auto b = new QPushButton(text);
    b->setObjectName(id);
    b->setCursor(Qt::PointingHandCursor);
    if (!symbol.isEmpty()) {
        b->setProperty("symbol", symbol);
        b->setIcon(icon(symbol, id == "primary" ? Qt::white : muted()));
        b->setIconSize({17, 17});
    }
    return b;
}
QHBoxLayout *row(QWidget *p, int space) {
    auto l = new QHBoxLayout(p);
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(space);
    return l;
}
QVBoxLayout *column(QWidget *p, int space) {
    auto l = new QVBoxLayout(p);
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(space);
    return l;
}
void applyTheme(int theme) {
    dark = theme == 2 || (theme == 0 && qApp->styleHints()->colorScheme() == Qt::ColorScheme::Dark);
    auto bg = dark ? "#131a26" : "#f6f8fc", nav = dark ? "#18202d" : "#eef2f9",
         hi = dark ? "#243c62" : "#deebff", hover = dark ? "#293649" : "#edf3fd";
    QPalette pal = qApp->palette();
    pal.setColor(QPalette::Window, bg);
    pal.setColor(QPalette::Base, surface());
    pal.setColor(QPalette::Text, text());
    pal.setColor(QPalette::WindowText, text());
    pal.setColor(QPalette::Highlight, hi);
    pal.setColor(QPalette::HighlightedText, text());
    pal.setColor(QPalette::Button, surface());
    pal.setColor(QPalette::ButtonText, text());
    pal.setColor(QPalette::PlaceholderText, muted());
    qApp->setPalette(pal);
    QString css = R"(
    QWidget {color:%1; outline:none;}
    QMainWindow, QDialog, QMessageBox, QWidget#root {background:%5;}
    QFrame#side {background:%6; border-right:1px solid %3;}
    QFrame#panel {background:%4; border:1px solid %3; border-radius:12px;}
    QFrame#processCard {background:%4; border:1px solid %3; border-radius:12px;}
    QFrame#cardSeparator {background:%3; border:none; min-height:1px; max-height:1px;}
    QFrame#details {background:transparent; border:none;}
    QLabel#measure {font-size:13px; font-weight:500;}
    QLabel#resourceTitle {font-size:25px; font-weight:500;}
    QLabel#deviceName {font-size:14px; font-weight:500;}
    QLabel {background:transparent;}
    QLabel[role="cardTitle"] {font-size:15px; font-weight:600;}
    QLabel[role="cardMetric"] {color:%2; font-size:12px;}
    QLabel[role="cardValue"] {font-size:13px; font-weight:500;}
    QLabel[role="cardPath"] {font-size:12px;}
    QLabel[role="cardCmdline"] {font-size:12px;}
    QLabel[role="cardSection"] {font-size:13px; font-weight:600;}
    QLabel#title{font-size:24px;font-weight:700;}
    QLabel#brand{font-size:20px;font-weight:700;}
    QLabel#h2{font-size:16px;font-weight:600;}
    QLabel#desc{color:%2;font-size:13px;}
    QLabel#small{color:%2;font-size:12px;}
    QLabel#big{font-size:27px;font-weight:600;}
    QLabel#badge, QLabel[role="cardBadge"]{color:%2;font-size:12px;border-radius:9px;background:%6;padding:2px 9px;}
    QPushButton, QLineEdit, QComboBox, QSpinBox {background:%4;border:1px solid %3;border-radius:7px; padding:0 12px;min-height:34px;}
    QLineEdit{padding:0 8px;selection-background-color:%7;}
    QLineEdit:focus,QSpinBox:focus,QComboBox:focus{border-color:%9;}
    QPushButton:hover,QComboBox:hover{background:%8;}
    QPushButton:pressed,QPushButton:checked {background:%7;color:%9;}
    QPushButton#primary{color:white;background:#316cf4;border:1px solid #316cf4;font-weight:500;}
    QPushButton#primary:hover{background:#255be0;}
    QPushButton#nav {text-align:left;padding:0 14px;min-height:42px;border:none;background:transparent;border-radius:8px;font-size:14px;}
    QPushButton#nav:hover {background:%8;}
    QPushButton#nav:checked {background:%7;color:%9;font-weight:600;}
    QPushButton#danger:enabled{color:#e05760;}
    QPushButton#danger:hover:enabled{background:rgba(240,85,95,23);}
    QPushButton#cardClose{padding:0;min-height:24px;min-width:24px;max-width:24px;max-height:24px;border:none;border-radius:6px;background:transparent;color:%2;font-size:18px;font-weight:500;}
    QPushButton#cardClose:hover{background:%8;color:%1;}
    QPushButton#cardClose:pressed{background:%7;color:%9;}
    QPushButton:disabled{color:%2;background:%5;}
    QFrame#segment{background:%5;border-radius:8px;border:1px solid %3;}
    QFrame#terminalPanel{background:%4;border:1px solid %3;border-radius:10px;}
    QLabel#terminalTitle{font-size:13px;font-weight:600;}
    QPushButton#tab{color:%2;border:1px solid transparent;background:transparent;min-height:28px;border-radius:6px;padding:0 10px;}
    QPushButton#tab:hover{background:%8;}
    QPushButton#tab:checked{background:%4;border:1px solid %3;color:%9;font-weight:600;}
    QPushButton#powerAccess{background:transparent; border:none; color:%9; text-align:left; padding:0; min-height:24px; font-size:13px;}
    QPushButton#powerAccess:hover{text-decoration:underline;}
    QTableView, QListWidget{background:%4;border:none;selection-background-color:%7;selection-color:%1;gridline-color:%3;}
    QTableView::item {padding:0 6px;border:none;border-bottom:1px solid %3;}
    QTableView::item:hover{background:%8;}
    QHeaderView,QHeaderView::section,QTableCornerButton::section {background:%5;color:%2;border:0;border-top:1px solid %3;border-bottom:1px solid %3;min-height:35px;padding:0 8px;font-size:12px;font-weight:500;}
    QHeaderView::section:hover{color:%9;background:%8;}
    QScrollBar:vertical{background:transparent;width:10px;margin:2px;}
    QScrollBar:horizontal{background:transparent;height:10px;margin:2px;}
    QScrollBar::handle{background:%2;border-radius:3px;min-height:32px;min-width:32px;}
    QScrollBar::add-line,QScrollBar::sub-line{height:0;width:0;}
    QScrollBar::add-page,QScrollBar::sub-page {background:transparent;}
    QMenu,QComboBox QAbstractItemView{background:%4;border:1px solid %3;padding:5px;}
    QMenu::item{padding:6px 20px;border-radius:4px;}
    QMenu::item:selected{background:%7;}
    QMenu::separator{height:1px;background:%3;margin:5px;}
    QMenu::item:disabled{color:%2;}
    QToolTip{background:%4;border:1px solid %3;padding:4px;color:%1;}
    QCheckBox {spacing:9px;}
    QProgressBar[role="cardBar"] {background:%5;border:none;border-radius:2px;min-height:5px;max-height:5px;}
    QProgressBar[role="cardBar"]::chunk {background:%9;border-radius:2px;}
    QListWidget#cardFiles {background:%5;border:1px solid %3;border-radius:6px;padding:2px;font-size:12px;}
    QScrollArea#cardScroll {background:transparent;border:none;}
    )";
    qApp->setStyleSheet(css.arg(text().name(), muted().name(), line().name(), surface().name(), bg, nav, hi,
                                hover, tint().name()));
    for (auto *w : qApp->allWidgets())
        if (auto b = qobject_cast<QPushButton *>(w)) {
            auto name = b->property("symbol").toString();
            if (!name.isEmpty())
                b->setIcon(icon(name, b->objectName() == "primary" ? Qt::white
                                      : b->isChecked()             ? tint()
                                                                   : muted()));
        }
}
QTableWidget *table() {
    auto t = new QTableWidget;
    t->verticalHeader()->hide();
    t->verticalHeader()->setDefaultSectionSize(38);
    t->setShowGrid(false);
    t->setSelectionBehavior(QAbstractItemView::SelectRows);
    t->setSelectionMode(QAbstractItemView::SingleSelection);
    t->setEditTriggers(QAbstractItemView::NoEditTriggers);
    t->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    t->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    t->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    t->setTextElideMode(Qt::ElideMiddle);
    t->setWordWrap(false);
    return t;
}
class Cell : public QTableWidgetItem {
  public:
    using QTableWidgetItem::QTableWidgetItem;
    bool operator<(const QTableWidgetItem &other) const override {
        bool a, b;
        auto x = text().toLongLong(&a);
        auto y = other.text().toLongLong(&b);
        if (a != b)
            return a;
        return a ? x < y : QTableWidgetItem::operator<(other);
    }
};
void fillTable(QTableWidget *v, const QStringList &titles, const QList<QStringList> &data, int stretch) {
    v->setUpdatesEnabled(false);
    bool sorted = v->isSortingEnabled();
    v->setSortingEnabled(false);
    v->clearSelection();
    v->setRowCount(0);
    v->setColumnCount(titles.size());
    v->setHorizontalHeaderLabels(titles);
    v->setRowCount(data.size());
    for (int i = 0; i < data.size(); ++i) {
        v->setRowHidden(i, false);
        for (int k = 0; k < titles.size(); ++k) {
            auto cell = new Cell(data[i].value(k));
            cell->setToolTip(Qt::convertFromPlainText(cell->text()));
            if (k == 0 && titles.first() == "进程" && cell->text() != "—")
                cell->setIcon(appIcon(cell->text()));
            v->setItem(i, k, cell);
        }
    }
    v->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    v->resizeColumnsToContents();
    for (int i = 0; i < titles.size(); ++i)
        v->setColumnWidth(i, qBound(95, v->columnWidth(i) + 14, 265));
    v->horizontalHeader()->setSectionResizeMode(stretch, QHeaderView::Stretch);
    v->setSortingEnabled(sorted);
    v->setUpdatesEnabled(true);
}
} // namespace ui

namespace {
void appendPoint(QVector<Point> &line, qint64 time, double value) {
    if (!line.isEmpty() && line.last().time >= time)
        line.clear();
    line.append({time, value});
    while (line.front().time < time - 60000)
        line.removeFirst();
}
void plot(QPainter &p, const QRectF &r, const QVector<Point> &points, QColor c, double maximum, qint64 start,
          qint64 end, bool small, bool straight = false) {
    if (points.empty() || start >= end)
        return;
    QPainterPath path;
    QPointF first, prev;
    qint64 last = 0;
    auto finish = [&] {
        if (!last)
            return;
        QLinearGradient fill(0, r.top(), 0, r.bottom());
        fill.setColorAt(0, ui::alpha(c, straight ? 46 : small ? 88 : 68));
        fill.setColorAt(1, ui::alpha(c, straight ? 28 : 7));
        auto shade = path;
        shade.lineTo(prev.x(), r.bottom());
        shade.lineTo(first.x(), r.bottom());
        shade.closeSubpath();
        p.fillPath(shade, fill);
        p.setPen(QPen(c, straight ? 1.4 : small ? 1.8 : 2., Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(Qt::NoBrush);
        p.drawPath(path);
        if (first == prev)
            p.drawPoint(prev);
        last = 0;
        path.clear();
    };
    for (const auto &pt : points) {
        if (pt.time < start || pt.time > end)
            continue;
        if (pt.time - last > 12500 || pt.value < 0)
            finish();
        if (pt.value < 0)
            continue;
        QPointF q(r.x() + r.width() * (pt.time - start) / (end - start),
                  r.bottom() - r.height() * qBound(0., pt.value / maximum, 1.));
        if (!last) {
            first = q;
            path.moveTo(q);
        } else if (!straight && q.x() - prev.x() > 3) {
            double mid = (q.x() + prev.x()) / 2;
            path.cubicTo(mid, prev.y(), mid, q.y(), q.x(), q.y());
        } else
            path.lineTo(q);
        prev = q;
        last = pt.time;
    }
    finish();
}

void perfGrid(QPainter &p, const QRectF &r, QColor c) {
    p.save();
    p.setRenderHint(QPainter::Antialiasing, false);
    p.setPen(ui::alpha(c, ui::dark ? 50 : 37));
    int cols = qBound(4, qRound(r.width() / 32), 30);
    int rows = qBound(3, qRound(r.height() / 28), 10);
    for (int i = 1; i < cols; ++i) {
        auto x = r.left() + i * r.width() / cols;
        p.drawLine(QPointF(x, r.top()), QPointF(x, r.bottom()));
    }
    for (int i = 1; i < rows; ++i) {
        auto y = r.top() + i * r.height() / rows;
        p.drawLine(QPointF(r.left(), y), QPointF(r.right(), y));
    }
    p.setPen(ui::alpha(c, 185));
    p.setBrush(Qt::NoBrush);
    p.drawRect(r);
    p.restore();
}
} // namespace

Tile::Tile(const Resource &item) : resource(item) {
    setSidebar(false);
    setCursor(Qt::PointingHandCursor);
    setCheckable(true);
    setAccessibleName(item.title);
    setToolTip(Qt::convertFromPlainText(item.detail.isEmpty() ? "查看" + item.title + "性能" : item.detail));
}
void Tile::setSidebar(bool on) {
    sidebar = on;
    setMinimumWidth(on ? 140 : 98);
    setFixedHeight(on ? 66 : 108);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    update();
}
void Tile::append(const Sample &s) {
    const double value = s.metric(resource.metric, resource.id);
    appendPoint(points, s.time, value);
    summary.clear();
    auto temperature = [&](double t) {
        if (t >= 0)
            summary << QString::number(t, 'f', 0) + " °C";
    };
    switch (resource.metric) {
    case 0:
        temperature(s.temp);
        if (s.mhz > 0)
            summary << QString::number(s.mhz / 1000, 'f', 2) + " GHz";
        break;
    case 1:
        summary << "可用 " + sizeText(s.available);
        break;
    case 2:
        for (const auto &disk : s.disks)
            if (disk.name == resource.id) {
                summary << "活动 " + percent(disk.busy);
                temperature(disk.temp);
            }
        break;
    case 3:
        summary << "↓ " + sizeText(s.down, true);
        break;
    case 4:
        for (const auto &gpu : s.gpus)
            if (gpu.id == resource.id) {
                temperature(gpu.temp);
                if (gpu.mhz >= 0)
                    summary << QString::number(gpu.mhz) + " MHz";
            }
        break;
    }
    setAccessibleDescription(ui::value(resource.metric, value) + "  " + summary.join("  "));
    update();
}
void Tile::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    int metric = resource.metric;
    auto c = ui::tint(metric);
    if (sidebar) {
        if (isChecked() || underMouse() || hasFocus()) {
            p.setPen(Qt::NoPen);
            p.setBrush(ui::alpha(c, isChecked() ? 32 : 16));
            p.drawRoundedRect(rect(), 6, 6);
            if (isChecked()) {
                p.setBrush(c);
                p.drawRoundedRect(0, 17, 3, 32, 1.5, 1.5);
            }
        }
        const int w = width() < 175 ? 44 : 57;
        QRectF r(10, 14, w, 38);
        p.fillRect(r, ui::surface());
        perfGrid(p, r, c);
        double high = metric == 2 || metric == 3 ? 1024 : 100;
        for (const auto &pt : std::as_const(points))
            high = qMax(high, pt.value);
        if (!points.isEmpty())
            plot(p, r, points, c, high, points.last().time - 60000, points.last().time, true, true);
        const int x = w + 19, room = width() - x - 4;
        auto line = [&](int y, QString text, int px, QColor color) {
            p.setFont(ui::font(px, y == 4 ? 500 : 400));
            p.setPen(color);
            p.drawText(x, y, room, 19, Qt::AlignVCenter,
                       p.fontMetrics().elidedText(text, Qt::ElideRight, room));
        };
        line(4, resource.title, 14, ui::text());
        line(24, ui::value(metric, points.isEmpty() ? -1 : points.last().value), 12, ui::text());
        line(42, summary.value(0), 11, ui::muted());
        return;
    }
    int margin = width() < 125 ? 8 : 13;
    double inset = isChecked() ? 1. : .5;
    QRectF r = QRectF(rect()).adjusted(inset, inset, -inset, -inset);
    p.setPen(QPen(isChecked() || underMouse() || hasFocus() ? c : ui::line(), 2 * inset));
    p.setBrush(ui::surface());
    p.drawRoundedRect(r, 11, 11);
    ui::icon(ui::symbols[metric], c).paint(&p, margin, 9, 18, 18);
    p.setFont(ui::font(width() < 125 ? 12 : 13, 500));
    p.setPen(isChecked() ? ui::text() : ui::muted());
    int labelWidth = width() - margin - 28;
    auto label = resource.title;
    if (metric == 2 && p.fontMetrics().horizontalAdvance("磁盘  " + label) <= labelWidth)
        label.prepend("磁盘  ");
    p.drawText(margin + 23, 6, labelWidth, 24, Qt::AlignVCenter,
               p.fontMetrics().elidedText(label, Qt::ElideMiddle, labelWidth));
    auto v = ui::value(metric, points.isEmpty() ? -1 : points.last().value);
    int px = 23;
    while (px > 12 && QFontMetrics(ui::font(px, 600)).horizontalAdvance(v) > width() - margin - 6)
        --px;
    p.setFont(ui::font(px, 600));
    p.setPen(ui::text());
    p.drawText(margin, 26, width() - margin - 4, 32, Qt::AlignVCenter, v);
    p.setFont(ui::font(11));
    p.setPen(ui::muted());
    auto extra = summary.join("  ·  ");
    int room = width() - margin - 5;
    if (p.fontMetrics().horizontalAdvance(extra) > room)
        extra = summary.value(0);
    p.drawText(margin, 56, room, 18, Qt::AlignVCenter,
               p.fontMetrics().elidedText(extra, Qt::ElideRight, room));
    if (points.isEmpty() || points.last().value < 0)
        return;
    double maximum = metric == 2 || metric == 3 ? 1024. : 8.;
    for (auto &pt : points)
        maximum = qMax(maximum, pt.value * 1.12);
    QPainterPath clip;
    clip.addRoundedRect(r.adjusted(1, 1, -1, -1), 10, 10);
    p.setClipPath(clip);
    plot(p, r.adjusted(0, 77, 0, -3), points, c, maximum,
         qMin(points.first().time, points.last().time - 1000), points.last().time, true);
}

namespace {
class LargeValue : public QLabel {
  public:
    LargeValue() {
        setTextFormat(Qt::PlainText);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        setFixedHeight(30);
    }
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        int px = 23;
        while (px > 12 && QFontMetrics(ui::font(px)).horizontalAdvance(text()) > width())
            --px;
        p.setFont(ui::font(px));
        p.setPen(ui::text());
        p.drawText(rect(), Qt::AlignVCenter | Qt::AlignLeft, text());
    }
};
} // namespace

DetailGrid::DetailGrid() {
    setObjectName("details");
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    auto row = ui::row(this, 22);
    mainGrid = new QGridLayout;
    mainGrid->setHorizontalSpacing(10);
    mainGrid->setVerticalSpacing(8);
    for (int i = 0; i < 3; ++i)
        mainGrid->setColumnStretch(i, 1);
    specGrid = new QGridLayout;
    specGrid->setVerticalSpacing(2);
    mainGrid->setAlignment(Qt::AlignTop);
    specGrid->setAlignment(Qt::AlignTop);
    row->addLayout(mainGrid, 60);
    row->addLayout(specGrid, 40);
    powerButton = ui::button("授权读取", {}, "powerAccess");
    powerButton->setParent(this);
    powerButton->hide();
}

void DetailGrid::setReadings(const QList<Reading> &main, const QList<Reading> &specs) {
    populate(main, true);
    populate(specs, false);
}

void DetailGrid::populate(const QList<Reading> &readings, bool primary) {
    auto &cells = primary ? mainCells : specCells;
    while (cells.size() < readings.size()) {
        auto box = new QWidget;
        auto label = ui::label({}, "small");
        QLabel *value;
        if (primary) {
            auto layout = ui::column(box, 0);
            value = new LargeValue;
            layout->addWidget(label);
            layout->addWidget(value);
            if (cells.size() == 2) {
                layout->addWidget(powerButton);
                powerButton->setFixedHeight(30);
            }
            mainGrid->addWidget(box, cells.size() / 3, cells.size() % 3);
        } else {
            auto layout = ui::row(box, 8);
            value = ui::label({}, "measure");
            value->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
            value->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
            layout->addWidget(label);
            layout->addWidget(value, 1);
            specGrid->addWidget(box, cells.size(), 0);
        }
        cells.append({box, label, value});
    }
    for (int i = 0; i < cells.size(); ++i) {
        const auto &cell = cells[i];
        cell.box->setVisible(i < readings.size());
        if (i >= readings.size())
            continue;
        const auto &r = readings[i];
        cell.label->setText(r.label);
        cell.value->setText(r.value);
        cell.value->setAccessibleName(r.label);
        cell.box->setToolTip(r.tip.isEmpty() ? r.label + "：" + r.value : r.tip);
        if (primary && i == 2) {
            cell.value->setVisible(!r.requestPower);
            powerButton->setVisible(r.requestPower);
        }
    }
}

Chart::Chart() {
    setMouseTracking(true);
    setMinimumHeight(160);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}
QRectF Chart::graph() const {
    if (!caption.isEmpty())
        return QRectF(rect()).adjusted(1, 22, -2, -23);
    return QRectF(rect()).adjusted(metric == 2 || metric == 3 ? 101 : 60, 14, -22, -30);
}
void Chart::setSeries(int i, const QVector<Point> &series, qint64 first, qint64 last, qint64 selection) {
    metric = i;
    points = series;
    start = first;
    end = last;
    selected = selection;
    hover = -1;
    update();
}
void Chart::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setFont(ui::font(12));
    auto r = graph();
    if (start >= end || r.width() <= 0)
        return;
    bool bytes = metric == 2 || metric == 3;
    double high = bytes ? 1024 : 100;
    bool valid = false;
    for (auto &pt : points) {
        if (bytes)
            high = qMax(high, pt.value * 1.1);
        if (pt.value >= 0)
            valid = true;
    }
    const auto color = ui::tint(metric);
    if (!caption.isEmpty()) {
        perfGrid(p, r, color);
        p.setPen(ui::muted());
        QRectF top(0, 0, width(), 19), bottom(0, r.bottom() + 3, width(), 19);
        p.drawText(top, Qt::AlignLeft | Qt::AlignVCenter, caption);
        p.drawText(top, Qt::AlignRight | Qt::AlignVCenter, bytes ? sizeText(high, true) : "100%");
        p.drawText(bottom, Qt::AlignLeft | Qt::AlignVCenter, "60 秒");
        p.drawText(bottom, Qt::AlignRight | Qt::AlignVCenter, "0");
    } else {
        for (int i = 0; i <= 4; ++i) {
            double y = r.bottom() - i * r.height() / 4;
            p.setPen(ui::line());
            p.drawLine(QPointF(r.left(), y), QPointF(r.right(), y));
            p.setPen(ui::muted());
            p.drawText(QRectF(0, y - 10, r.left() - 12, 20), Qt::AlignRight | Qt::AlignVCenter,
                       bytes ? sizeText(high * i / 4, true) : QString::number(i * 25) + "%");
            double x = r.left() + i * r.width() / 4;
            p.drawText(QRectF(qBound(0., x - 36, width() - 72.), r.bottom() + 6, 72, 21), Qt::AlignCenter,
                       ui::clock(start + i * (end - start) / 4));
        }
    }
    if (!valid) {
        p.drawText(r, Qt::AlignCenter, points.isEmpty() ? "暂无采样记录" : "等待可用读数");
        return;
    }
    plot(p, r, points, color, high, start, end, false, !caption.isEmpty());
    int idx = hover;
    if (idx < 0 && selected) {
        auto it = std::lower_bound(points.cbegin(), points.cend(), selected,
                                   [](const Point &pt, qint64 t) { return pt.time < t; });
        if (it != points.cend() && it->time == selected)
            idx = it - points.cbegin();
    }
    if (idx < 0 || idx >= points.size())
        return;
    auto pt = points[idx];
    double x = r.left() + r.width() * (pt.time - start) / (end - start);
    p.setPen(QPen(color, 1, Qt::DashLine));
    p.drawLine(QPointF(x, r.top()), QPointF(x, r.bottom()));
    p.setPen(QPen(color, 2));
    p.setBrush(ui::surface());
    if (pt.value >= 0)
        p.drawEllipse(QPointF(x, r.bottom() - r.height() * pt.value / high), 4, 4);
    QString msg = ui::clock(pt.time) + "   " + ui::value(metric, pt.value);
    int w = p.fontMetrics().horizontalAdvance(msg) + 22;
    QRectF tip(x + w + 15 < width() ? x + 10 : x - w - 10, r.top() + 3, w, 28);
    p.setPen(ui::line());
    p.drawRoundedRect(tip, 6, 6);
    p.setPen(ui::text());
    p.drawText(tip, Qt::AlignCenter, msg);
}
void Chart::mouseMoveEvent(QMouseEvent *e) {
    if (points.isEmpty() || end <= start)
        return;
    auto r = graph();
    qint64 t = start + (e->position().x() - r.left()) / r.width() * (end - start);
    auto it =
        std::lower_bound(points.cbegin(), points.cend(), t, [](auto &a, qint64 b) { return a.time < b; });
    if (it != points.cbegin() && (it == points.cend() || (it - 1)->time + it->time > 2 * t))
        --it;
    hover = it - points.cbegin();
    update();
}
void Chart::mousePressEvent(QMouseEvent *e) {
    mouseMoveEvent(e);
    if (picked && hover >= 0 && hover < points.size())
        picked(points[hover].time);
}
void Chart::leaveEvent(QEvent *) {
    hover = -1;
    update();
}
void CoreGrid::append(const Sample &sample) {
    end = sample.time;
    views[0].cores = sample.physicalCores();
    views[1].cores = sample.cores;
    for (auto &view : views) {
        QSet<int> online;
        for (const auto &core : std::as_const(view.cores)) {
            online.insert(core.id);
            appendPoint(view.series[core.id], end, core.usage);
        }
        view.series.removeIf([&](auto it) { return !online.contains(it.key()); });
    }
    arrange();
    update();
}
void CoreGrid::setLogical(bool logical) {
    mode = logical ? 1 : 0;
    arrange();
    update();
}
void CoreGrid::arrange() {
    int n = qMax(1, int(views[mode].cores.size()));
    int targetRows = qMax(1, qRound(std::sqrt(n / 1.65)));
    columns = qBound(1, (n + targetRows - 1) / targetRows, qMax(1, width() / 128));
    rows = (n + columns - 1) / columns;
    setMinimumHeight(100 * rows - 6 + 22);
}
void CoreGrid::resizeEvent(QResizeEvent *) {
    arrange();
}
void CoreGrid::paintEvent(QPaintEvent *event) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const auto &view = views[mode];
    p.setPen(ui::muted());
    p.setFont(ui::font(12));
    QRectF top(0, 0, width(), 19);
    p.drawText(top, Qt::AlignLeft | Qt::AlignVCenter, "利用率  ·  最近 60 秒");
    p.drawText(top, Qt::AlignRight | Qt::AlignVCenter, "100%");
    double w = (width() + 8.) / columns, h = (height() - 22 + 6.) / rows;
    for (int i = 0; i < view.cores.size(); ++i) {
        const auto &core = view.cores[i];
        QRectF box(i % columns * w + 1, i / columns * h + 23, w - 10, h - 8);
        if (!box.intersects(event->rect()))
            continue;
        const bool narrow = box.width() < (core.temp >= 0 ? 222 : 174);
        auto graph = box.adjusted(0, 0, 0, narrow ? -41 : -24);
        perfGrid(p, graph, ui::tint());
        plot(p, graph, view.series[core.id], ui::tint(), 100, end - 60000, end, true, true);
        auto label = mode ? QString("CPU %1").arg(core.id) : QString("核心 %1").arg(i);
        QRectF heading(box.left(), graph.bottom() + 2, box.width(), 20);
        p.setFont(ui::font(12, 500));
        p.setPen(ui::text());
        p.drawText(heading, Qt::AlignLeft | Qt::AlignVCenter, label);
        int offset = p.fontMetrics().horizontalAdvance(label) + 12;
        p.setFont(ui::font(narrow ? 11 : 12));
        p.setPen(ui::muted());
        QString data = core.mhz > 0 ? QString::number(core.mhz / 1000, 'f', 2) + " GHz" : "—";
        if (core.temp >= 0)
            data += "   ·   " + QString::number(core.temp, 'f', 0) + " °C";
        p.drawText(heading.translated(narrow ? 0 : offset, narrow ? 17 : 0), Qt::AlignLeft | Qt::AlignVCenter,
                   data);
        p.setFont(ui::font(13, 600));
        p.setPen(ui::tint());
        p.drawText(heading, Qt::AlignRight | Qt::AlignVCenter, percent(core.usage));
    }
}
