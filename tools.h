#pragma once
#include "metrics.h"
struct Records {
    QStringList headers;
    QList<QStringList> rows;
    QString error;
    explicit Records(QStringList titles) : headers(std::move(titles)) {}
};
Records services(bool system);
QString changeService(const QString &unit, bool start);
Records sockets();
Records startupEntries(const QString &directory);
QString setStartup(const QString &directory, const QString &file, bool enabled);
Records holders(const QString &path, const QList<Task> &tasks);
