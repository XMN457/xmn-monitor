#include "tools.h"
#include <unistd.h>
#include <sys/stat.h>

namespace {
QByteArray command(const QString &exe, const QStringList &args, QString &error) {
    QProcess p;
    auto env = QProcessEnvironment::systemEnvironment();
    env.insert("LC_ALL", "C");
    p.setProcessEnvironment(env);
    p.start("/usr/bin/" + exe, args, QIODevice::ReadOnly);
    if (!p.waitForStarted(2000) || !p.waitForFinished(6000)) {
        error = "无法执行 " + exe + "：" + p.errorString();
        p.kill();
        p.waitForFinished(500);
        return {};
    }
    if (p.exitStatus() != QProcess::NormalExit || p.exitCode()) {
        error = QString::fromUtf8(p.readAllStandardError()).trimmed().left(500);
        if (error.isEmpty())
            error = exe + " 执行失败";
        return {};
    }
    return p.readAllStandardOutput();
}
QString entry(const QByteArray &data, const QString &key) {
    bool main = false;
    for (auto line : QString::fromUtf8(data).split('\n')) {
        line = line.trimmed();
        if (line.startsWith('['))
            main = line == "[Desktop Entry]";
        else if (main && line.startsWith(key + "="))
            return line.mid(key.size() + 1);
    }
    return {};
}
} // namespace

Records services(bool system) {
    Records r({"服务名称", "状态", "子状态", "说明"});
    auto raw = command("systemctl",
                       {system ? "--system" : "--user", "list-units", "--all", "--type=service", "--no-pager",
                        "--plain", "--output=json"},
                       r.error);
    auto data = QJsonDocument::fromJson(raw);
    if (!data.isArray() && r.error.isEmpty())
        r.error = "无法读取 systemd 的服务列表";
    for (auto row : data.array()) {
        auto obj = row.toObject();
        QString active = obj["active"].toString();
        static const QMap<QString, QString> states = {{"active", "活动"},
                                                      {"inactive", "未运行"},
                                                      {"failed", "失败"},
                                                      {"activating", "启动中"},
                                                      {"deactivating", "停止中"}};
        r.rows.append({obj["unit"].toString(), states.value(active, active), obj["sub"].toString(),
                       obj["description"].toString()});
    }
    return r;
}
QString changeService(const QString &unit, bool start) {
    if (!unit.endsWith(".service") || unit.startsWith('-') || unit.contains('/') || unit.contains('*'))
        return "服务名称无效";
    QString err;
    command("systemctl", {"--user", "--no-ask-password", start ? "start" : "stop", "--", unit}, err);
    return err;
}
Records sockets() {
    Records r({"进程", "PID", "协议", "状态", "本地地址", "远端地址"});
    const auto data = QString::fromUtf8(command("ss", {"-H", "-n", "-t", "-u", "-a", "-p"}, r.error));
    static const QRegularExpression process("\\(\"([^\"]+)\",pid=(\\d+),");
    for (auto &line : data.split('\n', Qt::SkipEmptyParts)) {
        auto cells = line.simplified().split(' ');
        if (cells.size() < 6)
            continue;
        auto m = process.match(line);
        r.rows.append({m.hasMatch() ? m.captured(1) : "—", m.hasMatch() ? m.captured(2) : "—",
                       cells[0].toUpper(), cells[1], cells[4], cells[5]});
    }
    return r;
}
Records startupEntries(const QString &directory) {
    Records r({"启动项", "设置", "桌面文件", "适用桌面"});
    for (auto &fi : QDir(directory).entryInfoList({"*.desktop"}, QDir::Files | QDir::NoSymLinks)) {
        QFile f(fi.filePath());
        if (fi.size() > 1024 * 1024 || !f.open(QIODevice::ReadOnly))
            continue;
        auto data = f.readAll();
        auto name = entry(data, "Name[zh_CN]");
        if (name.isEmpty())
            name = entry(data, "Name");
        if (name.isEmpty())
            continue;
        auto scope = entry(data, "OnlyShowIn");
        r.rows.append({name, entry(data, "Hidden").toLower() == "true" ? "已禁用" : "已启用", fi.fileName(),
                       scope.isEmpty() ? "全部" : scope});
    }
    return r;
}
QString setStartup(const QString &directory, const QString &file, bool enabled) {
    if (file.contains('/') || !file.endsWith(".desktop"))
        return "无效的启动项";
    QFileInfo fi(QDir(directory).filePath(file));
    if (fi.isSymLink() || !fi.isFile() || fi.ownerId() != getuid() || fi.size() > 1024 * 1024)
        return "只支持当前用户的常规桌面文件";
    QFile in(fi.filePath());
    if (!in.open(QIODevice::ReadOnly))
        return in.errorString();
    auto lines = in.readAll().split('\n');
    in.close();
    bool main = false, found = false;
    for (int i = 0; i < lines.size(); ++i) {
        auto text = lines[i].trimmed();
        if (text.startsWith('[')) {
            main = text == "[Desktop Entry]";
            if (main) {
                found = true;
                lines.insert(++i, enabled ? "Hidden=false" : "Hidden=true");
            }
        } else if (main && text.startsWith("Hidden="))
            lines.removeAt(i--);
    }
    if (!found)
        return "桌面文件格式不受支持";
    auto data = lines.join('\n');
    QSaveFile out(fi.filePath());
    if (!out.open(QIODevice::WriteOnly) || out.write(data) != data.size() || !out.commit())
        return out.errorString();
    return {};
}
Records holders(const QString &path, const QList<Task> &tasks) {
    Records r({"进程", "PID", "用户", "打开的文件或目录"});
    QFileInfo fi(path);
    auto canonical = fi.canonicalFilePath();
    if (canonical.isEmpty()) {
        r.error = "请指定存在的本地文件或目录";
        return r;
    }
    bool dir = fi.isDir();
    auto prefix = canonical == "/" ? canonical : canonical + "/";
    struct stat target{};
    if (stat(QFile::encodeName(canonical), &target) != 0) {
        r.error = "无法读取路径";
        return r;
    }
    for (const auto &p : tasks) {
        if (p.uid != getuid())
            continue;
        QDir fds(QString("/proc/%1/fd").arg(p.pid));
        QSet<QString> hits;
        for (const auto &fd :
             fds.entryList(QDir::AllEntries | QDir::System | QDir::NoDotAndDotDot, QDir::Unsorted)) {
            const auto ref = fds.filePath(fd);
            if (dir) {
                auto name = QFileInfo(ref).readSymLink();
                if (name == canonical || name.startsWith(prefix))
                    hits.insert(name);
            } else {
                struct stat s{};
                if (stat(QFile::encodeName(ref), &s) == 0 && target.st_dev == s.st_dev &&
                    target.st_ino == s.st_ino) {
                    hits.insert(canonical);
                    break;
                }
            }
        }
        if (hits.isEmpty())
            continue;
        auto live = taskByPid(p.pid);
        if (!live || live->id() != p.id() || live->uid != p.uid)
            continue;
        for (auto &hit : hits)
            r.rows.append({p.name, QString::number(p.pid), p.user, hit});
    }
    return r;
}
