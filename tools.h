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
QStringList systemStartupDirectories();
Records startupEntries(const QString &directory);
Records systemStartupEntries(const QString &personalDirectory, const QStringList &systemDirectories);
QString setStartup(const QString &directory, const QString &file, bool enabled);
QString setSystemStartup(const QString &personalDirectory, const QString &file, bool enabled,
                         const QStringList &systemDirectories = systemStartupDirectories());
QString removeStartup(const QString &directory, const QString &file);
Records holders(const QString &path, const QList<Task> &tasks);
