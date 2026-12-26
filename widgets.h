// Nyamonitor shares these resource tiles, charts and detail grids across monitoring views.
#pragma once
#include <QtWidgets>
#include "history.h"

namespace ui {
extern bool dark;
QColor text();
QColor muted();
QColor line();
QColor surface();
QColor tint(int metric = 0);
QColor alpha(QColor c, int opacity);
QFont font(int px, int weight = 400);
QIcon icon(const QString &name, QColor color = {}, int size = 18);
QIcon appIcon(const QString &name);
void applyTheme(int theme);
QLabel *label(const QString &text, const QString &id = {});
QPushButton *button(const QString &text, const QString &symbol = {}, const QString &id = {});
QHBoxLayout *row(QWidget *parent = nullptr, int space = 8);
QVBoxLayout *column(QWidget *parent = nullptr, int space = 12);
QTableWidget *table();
void fillTable(QTableWidget *view, const QStringList &titles, const QList<QStringList> &data,
               int stretch = 0);
const QStringList symbols = {"cpu", "ram", "disk", "network", "gpu"};
QString value(int index, double n);
QString clock(qint64 ms);
} // namespace ui

struct Resource {
    int metric;
    QString id, title, detail;
    bool operator==(const Resource &) const = default;
};

class Tile : public QAbstractButton {
  public:
    explicit Tile(const Resource &item);
    const Resource resource;
    void append(const Sample &sample);
    void setSidebar(bool on);
    const QVector<Point> &series() const { return points; }

  private:
    void paintEvent(QPaintEvent *) override;
    QVector<Point> points;
    QStringList summary;
    bool sidebar = false;
};

struct Reading {
    QString label, value, tip = {};
    bool requestPower = false;
};
class DetailGrid : public QFrame {
    QGridLayout *mainGrid, *specGrid;
    struct Cell {
        QWidget *box;
        QLabel *label, *value;
    };
    QList<Cell> mainCells, specCells;
    void populate(const QList<Reading> &readings, bool primary);

  public:
    DetailGrid();
    QPushButton *powerButton;
    void setReadings(const QList<Reading> &main, const QList<Reading> &specs);
};

class Chart : public QWidget {
    QVector<Point> points;
    int metric = 0;
    qint64 start = 0, end = 0, selected = 0;
    QRectF graph() const;
    void paintEvent(QPaintEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void leaveEvent(QEvent *) override;
    int hover = -1;
    QString caption;

  public:
    Chart();
    void setCaption(const QString &text) { caption = text; }
    std::function<void(qint64)> picked;
    void setSeries(int index, const QVector<Point> &series, qint64 first, qint64 last, qint64 selection = 0);
};
class CoreGrid : public QWidget {
    struct View {
        QVector<Core> cores;
        QHash<int, QVector<Point>> series;
    } views[2];
    int mode = 0, columns = 1, rows = 1;
    qint64 end = 0;
    void arrange();
    void resizeEvent(QResizeEvent *) override;
    void paintEvent(QPaintEvent *) override;

  public:
    void append(const Sample &sample);
    void setLogical(bool logical);
    int physicalCount() const { return views[0].cores.size(); }
};
