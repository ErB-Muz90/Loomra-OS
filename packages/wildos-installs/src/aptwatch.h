#pragma once

#include <QDBusContext>
#include <QElapsedTimer>
#include <QFileSystemWatcher>
#include <QHash>
#include <QObject>
#include <QSet>
#include <QStringList>
#include <QTimer>

class Service;
struct Job;

// apt and dpkg run outside PackageKit: in a terminal, from a script, by
// Steam's setup. The apt hook (installs-apt-hook) reports each dpkg run
// with its package list; downloads, which come before any hook, are seen
// from apt's partial download folder. Progress then comes from
// /var/log/dpkg.log and the text from /var/log/apt/term.log, so apt itself
// is never slowed or made to wait.
class AptWatch : public QObject
{
    Q_OBJECT

public:
    explicit AptWatch(Service *service, QObject *parent = nullptr);

    bool busy() const { return !m_runs.isEmpty(); }
    // How the apt run inside a terminal's job ended, once it has: false
    // when nothing ran apt there.
    bool outcome(const QString &jobId, bool *ok, QString *message) const;

    void aptRun(uint pid, const QString &listFile, quint64 dpkgPos, quint64 termPos);
    void dpkgRun(uint pid, quint64 dpkgPos);

    // The packages an install command line asks for ("sudo apt install -y
    // steam" gives steam), and whether it is an install command at all.
    static QStringList requestedPackages(const QStringList &argv, bool *isInstall = nullptr);

private:
    enum class Mode {
        Own, // a job of its own: state, progress and text
        Relay, // inside a terminal's job: state and progress, the terminal sends the text
        PackageKit, // inside a PackageKit job: steps and text, PackageKit gives state and progress
        Helper, // inside a Loomra OS helper's job: text only
        Ignore, // updates and removals
    };
    struct Run {
        uint pid = 0;
        QString jobId;
        Mode mode = Mode::Ignore;
        QStringList requested;
        QStringList debs;
        QStringList configureOnly;
        QStringList removes;
        QSet<QString> fresh;
        QSet<QString> unpacked, installed, removed;
        QString current;
        QString currentAction;
        qint64 dpkgPos = -1;
        qint64 termPos = -1;
        QByteArray dpkgRest;
        QByteArray termRest;
        bool dpkgSeen = false;
        qint64 startedSecs = 0;
        quint64 totalBytes = 0;
        quint64 bytes = 0;
        quint64 speed = 0;
        QElapsedTimer tick;
    };

    void scanDownloads();
    void poll();
    void readLogs(Run &run);
    void handleDpkgLine(Run &run, const QByteArray &line);
    void report(Run &run);
    void measureDownload(Run &run);
    void finishRun(Run &run);
    void nameJob(Job *job, const QStringList &packages);
    Mode classify(uint pid, Job **job) const;
    QString key(const QString &package) const;
    void fetchDownloadSize(uint pid, const QStringList &requested);

    Service *m_service;
    QHash<uint, Run> m_runs;
    QSet<uint> m_ignored;
    QHash<QString, QPair<bool, QString>> m_outcomes;
    QFileSystemWatcher m_partial;
    QTimer m_poll;
    QString m_arch;
};

// org.wildos.Installs1.Hooks on /org/wildos/Installs/Hooks: where the apt
// and dpkg hooks report, root only.
class Hooks : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.wildos.Installs1.Hooks")

public:
    Hooks(AptWatch *apt, QObject *parent = nullptr);

public Q_SLOTS:
    Q_SCRIPTABLE void AptRun(uint pid, const QString &listFile, qulonglong dpkgLogPos, qulonglong termLogPos);
    Q_SCRIPTABLE void DpkgRun(uint pid, qulonglong dpkgLogPos);

private:
    bool fromRoot();
    AptWatch *m_apt;
};
