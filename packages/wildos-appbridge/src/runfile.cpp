#include "runfile.h"
#include "appimage.h"
#include "bridge.h"

#include <KApplicationTrader>
#include <KIO/ApplicationLauncherJob>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMimeDatabase>
#include <QProcess>
#include <QStandardPaths>
#include <QUrl>

#include <unistd.h>

QString RunFile::s_path;
bool RunFile::s_safeBox = false;

void RunFile::setFile(const QString &path, bool safeBox)
{
    s_path = path;
    s_safeBox = safeBox;
}

RunFile::RunFile(QObject *parent)
    : QObject(parent)
    , m_path(QFileInfo(s_path).absoluteFilePath())
    , m_kind(RunCheck::kind(m_path))
    , m_site(RunCheck::origin(m_path))
{
    // The safe box runs programs sealed off; a script would only open in
    // its editor there, so it isn't offered for one.
    m_safeBox = s_safeBox && m_kind == RunCheck::Kind::Program && !QStandardPaths::findExecutable(QStringLiteral("wildos-safebox")).isEmpty();

    const QString name = fileName();
    if (!QFileInfo(m_path).isReadable()) {
        cannot(tr("%1 can't be read. It may belong to another account, or the drive it's on may be gone.").arg(name));
        return;
    }
    if (m_kind == RunCheck::Kind::None) {
        cannot(tr("%1 isn't a program or a script, so there's nothing to run.").arg(name));
        return;
    }
    const quint16 machine = RunCheck::elfMachine(m_path);
    if (machine != 0 && RunCheck::hostMachine() != 0 && machine != RunCheck::hostMachine()) {
        cannot(tr("%1 is made for a different type of processor, so it can't run on this PC. "
                  "Download the version marked x86_64 or amd64 instead.").arg(name));
        return;
    }
    // A drive mounted so nothing on it runs is a choice someone made. A
    // shell could still read a script off it, but that would step round
    // the setting, so it is explained instead.
    switch (RunCheck::place(m_path, QDir::homePath())) {
    case RunCheck::Place::HomeForbids:
        cannot(tr("This PC is set up so programs can't run from your Home folder, as a security setting. "
                  "Loomra OS won't work round it. Install apps from the Store, or ask whoever manages this PC."));
        return;
    case RunCheck::Place::DriveForbids:
        cannot(tr("Programs can't run from the drive %1 is on. Copy it to a folder in Home, such as Downloads, and open it from there.").arg(name));
        return;
    case RunCheck::Place::Runs:
        break;
    }
    if (m_kind != RunCheck::Kind::Program) {
        const QString missing = RunCheck::missingProgram(RunCheck::scriptCommand(m_path));
        if (!missing.isEmpty()) {
            cannot(tr("%1 needs %2, which isn't on this PC.").arg(name, missing));
        }
    }
}

QString RunFile::fileName() const
{
    return QFileInfo(m_path).fileName();
}

QString RunFile::fromText() const
{
    return AppImageFiles::placeText(m_path);
}

QString RunFile::kind() const
{
    switch (m_kind) {
    case RunCheck::Kind::Program:
        return QStringLiteral("program");
    case RunCheck::Kind::Installer:
        return QStringLiteral("installer");
    case RunCheck::Kind::Script:
    case RunCheck::Kind::None:
        break;
    }
    return QStringLiteral("script");
}

bool RunFile::canEdit() const
{
    return m_kind == RunCheck::Kind::Script;
}

void RunFile::cannot(const QString &message)
{
    m_state = QStringLiteral("cannot");
    m_message = message;
    Q_EMIT stateChanged();
}

void RunFile::run()
{
    if (m_state != QLatin1String("ask")) {
        return;
    }
    // The person has said yes, so their own copy is marked as a program,
    // as a Windows file is unblocked once it has been allowed to run.
    // Someone else's file is left as it is.
    const QFileInfo info(m_path);
    if (!info.isExecutable() && info.ownerId() == ::getuid()) {
        QFile::setPermissions(m_path, QFile::permissions(m_path) | QFileDevice::ExeOwner);
    }
    if (m_kind == RunCheck::Kind::Program ? runProgram() : runScript()) {
        close();
    }
}

bool RunFile::runProgram()
{
    const QString program = AppImageFiles::runnablePath(m_path);
    if (program.isEmpty()) {
        cannot(tr("%1 can't run from here. Copy it to a folder in Home, such as Downloads, and try again.").arg(fileName()));
        return false;
    }
    if (!QProcess::startDetached(program, {}, QFileInfo(m_path).absolutePath())) {
        cannot(tr("%1 didn't start.").arg(fileName()));
        return false;
    }
    return true;
}

bool RunFile::runScript()
{
    // Installers ask questions and print what they do, so they run in a
    // Terminal window that stays open at the end until Enter, with the
    // outcome in words. One that opens a setup window of its own (GOG's)
    // shows it on top.
    const QStringList command = RunCheck::scriptCommand(m_path);
    const QString done = tr("Finished. Press Enter to close this window.");
    const QString failed = tr("It stopped with an error (code %1). Press Enter to close this window.");
    const QString wrapper = QStringLiteral(
        "\"${@:3}\"; code=$?; printf '\\n'; "
        "if [ \"$code\" -eq 0 ]; then printf '%s' \"$1\"; else printf '%s' \"${2//%1/$code}\"; fi; "
        "read -r _; exit \"$code\"");
    const QStringList bash = {QStringLiteral("/bin/bash"), QStringLiteral("-c"), wrapper, fileName(), done, failed};
    const QString folder = QFileInfo(m_path).absolutePath();
    const QString terminal = QStandardPaths::findExecutable(QStringLiteral("wildos-terminal"));
    bool started = false;
    if (!terminal.isEmpty()) {
        started = QProcess::startDetached(terminal, QStringList{QStringLiteral("--workdir"), folder, QStringLiteral("-e")} + bash + command, folder);
    } else if (const QString other = QStandardPaths::findExecutable(QStringLiteral("x-terminal-emulator")); !other.isEmpty()) {
        started = QProcess::startDetached(other, QStringList{QStringLiteral("-e")} + bash + command, folder);
    }
    if (!started) {
        cannot(tr("Terminal didn't open, so %1 can't run.").arg(fileName()));
    }
    return started;
}

void RunFile::edit()
{
    const QString type = QMimeDatabase().mimeTypeForFile(m_path).name();
    KService::Ptr editor = KApplicationTrader::preferredService(type);
    if (!editor) {
        editor = KApplicationTrader::preferredService(QStringLiteral("text/plain"));
    }
    if (!editor) {
        close();
        return;
    }
    auto job = new KIO::ApplicationLauncherJob(editor);
    job->setUrls({QUrl::fromLocalFile(m_path)});
    connect(job, &KJob::result, this, &RunFile::close);
    job->start();
}

void RunFile::runInSafeBox()
{
    QProcess::startDetached(QStringLiteral("wildos-safebox"), {m_path}, QFileInfo(m_path).absolutePath());
    close();
}

void RunFile::close()
{
    QCoreApplication::quit();
}

void RunFile::setDialogGeometry(QQuickWindow *window, const QRectF &rect, qreal radius)
{
    Bridge::shapeWindow(window, rect, radius);
}
