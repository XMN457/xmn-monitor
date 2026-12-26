#pragma once
#include "metrics.h"
#include <sqlite3.h>

struct Point {
    qint64 time;
    double value;
};
class History {
    sqlite3 *db = nullptr;
    qint64 last = 0, pruned = 0;
    bool prune(qint64 now);

  public:
    explicit History(const QString &folder);
    ~History();
    Q_DISABLE_COPY(History)
    bool save(const Sample &s);
    QVector<Point> range(qint64 start, int metric, const QString &device = {}) const;
    bool hasLegacyGpu() const;
    QList<Task> leaders(qint64 time) const;
    bool clear();
    bool ready() const { return db != nullptr; }
};
