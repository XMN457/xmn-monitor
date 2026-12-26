#include "history.h"

namespace {
struct Query {
    sqlite3_stmt *p = nullptr;
    Query(sqlite3 *db, const char *sql) {
        if (db)
            sqlite3_prepare_v2(db, sql, -1, &p, nullptr);
    }
    ~Query() { sqlite3_finalize(p); }
};
} // namespace

History::History(const QString &folder) {
    if (!QDir().mkpath(folder))
        return;
    const auto path = folder + "/activity.sqlite3";
    if (sqlite3_open(QFile::encodeName(path), &db) != SQLITE_OK ||
        !QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner) ||
        sqlite3_exec(
            db,
            "PRAGMA synchronous=NORMAL; PRAGMA secure_delete=ON; PRAGMA foreign_keys=ON;"
            "CREATE TABLE IF NOT EXISTS samples(t INTEGER PRIMARY KEY,cpu REAL,ram REAL,io REAL,net "
            "REAL,gpu REAL,top BLOB);"
            "CREATE TABLE IF NOT EXISTS device_samples("
            "t INTEGER REFERENCES samples(t) ON DELETE CASCADE,metric INTEGER,device TEXT,value REAL,"
            "PRIMARY KEY(metric,device,t)) WITHOUT ROWID;"
            "CREATE INDEX IF NOT EXISTS device_time ON device_samples(t);",
            nullptr, nullptr, nullptr) != SQLITE_OK ||
        !prune(QDateTime::currentMSecsSinceEpoch())) {
        sqlite3_close(db);
        db = nullptr;
    }
}
History::~History() {
    sqlite3_close(db);
}
bool History::prune(qint64 now) {
    Query q(db, "DELETE FROM samples WHERE t < ?");
    if (!q.p)
        return false;
    sqlite3_bind_int64(q.p, 1, now - 86400000);
    if (sqlite3_step(q.p) != SQLITE_DONE)
        return false;
    pruned = now;
    return true;
}
bool History::save(const Sample &s) {
    if (!db)
        return false;
    if (s.cpu < 0 || (last && s.time >= last && s.time - last < 5000))
        return true;
    if (s.time - pruned > 60000 && !prune(s.time))
        return false;
    QList<const Task *> sorted;
    for (const auto &p : s.tasks)
        if (p.cpu >= 0)
            sorted << &p;
    QJsonArray list;
    QSet<int> seen;
    for (bool ram : {false, true}) {
        auto n = qMin<qsizetype>(8, sorted.size());
        std::partial_sort(sorted.begin(), sorted.begin() + n, sorted.end(), [ram](auto a, auto b) {
            if (!ram && a->cpu != b->cpu)
                return a->cpu > b->cpu;
            return a->rss > b->rss;
        });
        for (auto p : sorted.first(n))
            if (!seen.contains(p->pid)) {
                list.append(QJsonArray{p->name, p->pid, p->cpu, p->rss});
                seen.insert(p->pid);
            }
    }
    auto data = QJsonDocument(list).toJson(QJsonDocument::Compact);
    Query q(db, "INSERT OR REPLACE INTO samples VALUES (?,?,?,?,?,?,?)");
    Query devices(db, "INSERT INTO device_samples VALUES (?,?,?,?)");
    if (!q.p || !devices.p || sqlite3_exec(db, "BEGIN", nullptr, nullptr, nullptr) != SQLITE_OK)
        return false;
    auto rollback = qScopeGuard([this] { sqlite3_exec(db, "ROLLBACK", nullptr, nullptr, nullptr); });
    sqlite3_bind_int64(q.p, 1, s.time);
    for (int i = 0; i < 5; ++i)
        sqlite3_bind_double(q.p, 2 + i, s.metric(i));
    sqlite3_bind_blob(q.p, 7, data.constData(), data.size(), SQLITE_TRANSIENT);
    if (sqlite3_step(q.p) != SQLITE_DONE)
        return false;
    auto saveDevice = [&](int metric, const QString &id, double value) {
        sqlite3_reset(devices.p);
        sqlite3_bind_int64(devices.p, 1, s.time);
        sqlite3_bind_int(devices.p, 2, metric);
        sqlite3_bind_text(devices.p, 3, id.toUtf8().constData(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_double(devices.p, 4, value);
        return sqlite3_step(devices.p) == SQLITE_DONE;
    };
    for (const auto &disk : s.disks)
        if (!saveDevice(2, disk.name, disk.throughput()))
            return false;
    for (const auto &gpu : s.gpus)
        if (!saveDevice(4, gpu.id, gpu.usage))
            return false;
    if (sqlite3_exec(db, "COMMIT", nullptr, nullptr, nullptr) != SQLITE_OK)
        return false;
    rollback.dismiss();
    last = s.time;
    return true;
}
bool History::hasLegacyGpu() const {
    // The old GPU column didn't record a card identifier. Keep it separate from all new curves.
    Query q(db, "SELECT 1 FROM samples WHERE gpu>=0 LIMIT 1");
    return q.p && sqlite3_step(q.p) == SQLITE_ROW;
}
QVector<Point> History::range(qint64 start, int metric, const QString &device) const {
    QVector<Point> points;
    const char *sql = "SELECT t,cpu,ram,io,net,gpu FROM samples WHERE t>=? ORDER BY t";
    if (!device.isEmpty())
        sql = "SELECT t,value FROM device_samples WHERE t>=? AND metric=? AND device=? ORDER BY t";
    else if (metric == 4)
        sql = "SELECT t,gpu FROM samples WHERE t>=? AND gpu>=0 ORDER BY t";
    Query q(db, sql);
    if (!q.p || metric < 0 || metric >= 5)
        return {};
    sqlite3_bind_int64(q.p, 1, start);
    if (!device.isEmpty()) {
        sqlite3_bind_int(q.p, 2, metric);
        sqlite3_bind_text(q.p, 3, device.toUtf8().constData(), -1, SQLITE_TRANSIENT);
    }
    const int column = device.isEmpty() && metric != 4 ? metric + 1 : 1;
    while (sqlite3_step(q.p) == SQLITE_ROW)
        points.append({sqlite3_column_int64(q.p, 0), sqlite3_column_double(q.p, column)});
    return points;
}
QList<Task> History::leaders(qint64 t) const {
    Query q(db, "SELECT top FROM samples WHERE t=?");
    if (!q.p)
        return {};
    sqlite3_bind_int64(q.p, 1, t);
    if (sqlite3_step(q.p) != SQLITE_ROW)
        return {};
    QByteArray bytes(static_cast<const char *>(sqlite3_column_blob(q.p, 0)), sqlite3_column_bytes(q.p, 0));
    auto arr = QJsonDocument::fromJson(bytes).array();
    QList<Task> result;
    for (auto item : arr) {
        auto a = item.toArray();
        if (a.size() != 4)
            continue;
        Task p;
        p.name = a[0].toString();
        p.pid = a[1].toInt();
        p.cpu = a[2].toDouble();
        p.rss = a[3].toInteger();
        result.append(p);
    }
    return result;
}
bool History::clear() {
    last = 0;
    return db && sqlite3_exec(db, "DELETE FROM samples", nullptr, nullptr, nullptr) == SQLITE_OK;
}
