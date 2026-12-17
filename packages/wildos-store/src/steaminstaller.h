#pragma once

#include <QObject>
#include <QPointer>
#include <QProcess>

// Steam is installed by Settings' settings-steam helper rather than by
// PackageKit: Valve's package needs dpkg's i386 architecture, Valve's 32-bit
// libraries from the repository the package itself adds, and Steam and
// 32-bit apps on, none of which a plain package install does. Without them
// Steam asks for sudo in a terminal the first time it starts, and its
// 32-bit client can't run. The helper runs as root through pkexec, which
// asks for the password, and reports each step on its output.
class SteamInstaller : public QObject
{
    Q_OBJECT

public:
    explicit SteamInstaller(QObject *parent = nullptr);
    ~SteamInstaller() override;

    // Settings is new enough to have the helper.
    static bool isAvailable();
    // Steam and 32-bit apps is on but the kernel started without them, so
    // Steam can't open until the next start-up.
    static bool restartPending();
    // Plasma's restart, so open apps get the chance to save.
    static void restartComputer();

    bool isRunning() const;
    void install(int job);

Q_SIGNALS:
    // The same shape as the other backends' progress. status is auth,
    // download, install or setup (turning 32-bit apps on).
    void progress(int job, int percent, const QString &status, const QString &detail, qint64 done, qint64 total);
    // A password prompt closed without one finishes with ok false and an
    // empty error.
    void finished(int job, bool ok, const QString &error);

private:
    void readLines();

    QPointer<QProcess> m_process;
    int m_job = -1;
    int m_failure = 0;
    QByteArray m_buffer;
    QString m_phase;
};
