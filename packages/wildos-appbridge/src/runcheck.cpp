#include "runcheck.h"

#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QUrl>

#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/xattr.h>

namespace RunCheck
{
namespace
{
QByteArray head(const QString &path, qint64 size)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    return file.read(size);
}

bool endsWithScriptName(const QString &path)
{
    const QString suffix = QFileInfo(path).suffix().toLower();
    return suffix == QLatin1String("sh") || suffix == QLatin1String("run") || suffix == QLatin1String("bash");
}
}

Kind kind(const QString &path)
{
    const QByteArray bytes = head(path, 64 * 1024);
    if (bytes.isEmpty()) {
        return Kind::None;
    }
    if (bytes.startsWith("\x7f" "ELF")) {
        return Kind::Program;
    }
    // A script names its shell on the first line. One that doesn't still
    // counts when it is named like one and is text, as a hand-written
    // install.sh often is.
    const bool shebang = bytes.startsWith("#!");
    if (!shebang && !(endsWithScriptName(path) && !bytes.left(4096).contains('\0'))) {
        return Kind::None;
    }
    // Makeself writes its name in the header it puts before the archive,
    // which is all text and well inside the first 64 KiB.
    if (bytes.contains("Makeself") || bytes.contains("makeself")) {
        return Kind::Installer;
    }
    return Kind::Script;
}

quint16 elfMachine(const QString &path)
{
    const QByteArray bytes = head(path, 20);
    if (bytes.size() < 20 || !bytes.startsWith("\x7f" "ELF")) {
        return 0;
    }
    const quint16 a = quint8(bytes.at(18));
    const quint16 b = quint8(bytes.at(19));
    return bytes.at(5) == 1 ? quint16(a | (b << 8)) : quint16(b | (a << 8));
}

quint16 hostMachine()
{
#if defined(__x86_64__)
    return 62;
#elif defined(__aarch64__)
    return 183;
#else
    return 0;
#endif
}

QStringList scriptCommand(const QString &path)
{
    QByteArray line = head(path, 256);
    QStringList command;
    if (line.startsWith("#!")) {
        line = line.mid(2);
        const qsizetype end = line.indexOf('\n');
        if (end >= 0) {
            line.truncate(end);
        }
        const QString text = QString::fromLocal8Bit(line).trimmed();
        const qsizetype gap = text.indexOf(QRegularExpression(QStringLiteral("\\s")));
        const QString interpreter = gap < 0 ? text : text.left(gap);
        const QString argument = gap < 0 ? QString() : text.mid(gap).trimmed();
        if (!interpreter.isEmpty()) {
            command << interpreter;
            if (!argument.isEmpty()) {
                command << argument;
            }
        }
    }
    if (command.isEmpty()) {
        command << QStringLiteral("/bin/sh");
    }
    // A shell named by a path this PC keeps elsewhere, such as
    // /usr/local/bin/bash, is the same shell.
    const QString name = QFileInfo(command.constFirst()).fileName();
    static const QStringList shells = {QStringLiteral("sh"), QStringLiteral("bash"), QStringLiteral("dash"), QStringLiteral("zsh"), QStringLiteral("ksh")};
    if (!QFileInfo(command.constFirst()).isExecutable() && shells.contains(name)) {
        const QString found = QStandardPaths::findExecutable(name);
        if (!found.isEmpty()) {
            command[0] = found;
        }
    }
    command << path;
    return command;
}

QString missingProgram(const QStringList &command)
{
    if (command.isEmpty()) {
        return {};
    }
    if (!QFileInfo(command.constFirst()).isExecutable()) {
        return QFileInfo(command.constFirst()).fileName();
    }
    // "#!/usr/bin/env python3" needs python3, not env.
    if (QFileInfo(command.constFirst()).fileName() == QLatin1String("env") && command.size() > 2) {
        const QStringList words = command.at(1).split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
        for (const QString &word : words) {
            if (word.startsWith(QLatin1Char('-')) || word.contains(QLatin1Char('='))) {
                continue;
            }
            return QStandardPaths::findExecutable(word).isEmpty() ? word : QString();
        }
    }
    return {};
}

Place place(const QString &path, const QString &home)
{
    const QByteArray encoded = QFile::encodeName(path);
    struct statvfs drive {};
    if (::statvfs(encoded.constData(), &drive) != 0 || !(drive.f_flag & ST_NOEXEC)) {
        return Place::Runs;
    }
    struct stat file {};
    struct stat homeDir {};
    if (::stat(encoded.constData(), &file) == 0 && ::stat(QFile::encodeName(home).constData(), &homeDir) == 0 && file.st_dev == homeDir.st_dev) {
        return Place::HomeForbids;
    }
    return Place::DriveForbids;
}

QString hostOf(const QString &url)
{
    const QUrl parsed(url);
    if (!parsed.isValid() || parsed.isLocalFile() || parsed.host().isEmpty()) {
        return {};
    }
    QString host = parsed.host();
    if (host.startsWith(QLatin1String("www."))) {
        host.remove(0, 4);
    }
    return host;
}

QString origin(const QString &path)
{
    char value[2048];
    const ssize_t size = ::getxattr(QFile::encodeName(path).constData(), "user.xdg.origin.url", value, sizeof(value));
    if (size <= 0) {
        return {};
    }
    return hostOf(QString::fromUtf8(value, size));
}
}
