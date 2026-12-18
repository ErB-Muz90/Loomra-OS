#include "updaterestart.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>

namespace
{
// The names their main programs run under, as packaged for Debian or by
// the browser makers.
const QStringList chromiumNames{
    QStringLiteral("brave"),   QStringLiteral("chrome"),      QStringLiteral("chromium"), QStringLiteral("chromium-browser"),
    QStringLiteral("msedge"),  QStringLiteral("vivaldi-bin"), QStringLiteral("opera"),    QStringLiteral("thorium"),
};

QByteArray readAll(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

// A flatpak keeps its own copy of the program, which only flatpak run
// can start again.
QString flatpakId(const QByteArray &cgroup)
{
    static const QRegularExpression scope(QStringLiteral("app-flatpak-([A-Za-z0-9_.]+)-[0-9]+\\.scope"));
    const QRegularExpressionMatch m = scope.match(QString::fromUtf8(cgroup));
    return m.hasMatch() ? m.captured(1) : QString();
}
}

namespace UpdateRestart
{
QList<Browser> browsers(const QString &procRoot, uint uid)
{
    QList<Browser> found;
    const QDir proc(procRoot);
    const QStringList entries = proc.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString &entry : entries) {
        bool numeric = false;
        const qint64 pid = entry.toLongLong(&numeric);
        if (!numeric || pid <= 0) {
            continue;
        }
        const QString dir = proc.filePath(entry);
        if (QFileInfo(dir).ownerId() != uid) {
            continue;
        }
        const QByteArray cmdline = readAll(dir + QStringLiteral("/cmdline"));
        // Helpers (renderers, the GPU process, the zygote) carry --type=,
        // and may have rewritten their whole command line into one string.
        if (cmdline.isEmpty() || cmdline.contains("--type=")) {
            continue;
        }
        QStringList args;
        for (const QByteArray &arg : cmdline.split('\0')) {
            if (!arg.isEmpty()) {
                args << QString::fromUtf8(arg);
            }
        }
        if (args.isEmpty() || !chromiumNames.contains(QFileInfo(args.first()).fileName())) {
            continue;
        }
        Browser browser;
        browser.pid = pid;
        const QString flatpak = flatpakId(readAll(dir + QStringLiteral("/cgroup")));
        if (!flatpak.isEmpty()) {
            browser.reopen = {QStringLiteral("flatpak"), QStringLiteral("run"), flatpak};
        } else {
            browser.reopen << args.first();
            // Its own switches (a profile, the display back end) come back
            // with it; a page or file it was opened with does not open twice.
            for (const QString &arg : args.mid(1)) {
                if (arg.startsWith(QLatin1String("--")) && arg != QLatin1String("--restore-last-session")) {
                    browser.reopen << arg;
                }
            }
        }
        browser.reopen << QStringLiteral("--restore-last-session");
        found << browser;
    }
    return found;
}

bool saveReopen(const QString &path, const QList<QStringList> &commands)
{
    QJsonArray list;
    for (const QStringList &command : commands) {
        list.append(QJsonArray::fromStringList(command));
    }
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        return false;
    }
    f.write(QJsonDocument(list).toJson(QJsonDocument::Compact));
    return f.commit();
}

QList<QStringList> takeReopen(const QString &path, const QDateTime &bootedAt)
{
    const QFileInfo info(path);
    if (!info.exists() || (bootedAt.isValid() && info.lastModified() >= bootedAt)) {
        return {};
    }
    const QByteArray text = readAll(path);
    QFile::remove(path);
    QList<QStringList> commands;
    for (const QJsonValue &v : QJsonDocument::fromJson(text).array()) {
        QStringList command;
        for (const QJsonValue &arg : v.toArray()) {
            command << arg.toString();
        }
        if (!command.isEmpty() && !command.first().isEmpty()) {
            commands << command;
        }
    }
    return commands;
}
}
