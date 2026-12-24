#pragma once

#include "types.h"

#include <QDBusContext>
#include <QDBusMessage>
#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QTimer>

class QDBusServiceWatcher;

struct Job {
    QString id;
    quint64 serial = 0;
    // What the desktop sees.
    QVariantMap props;
    uint owner = 0;
    bool finished = false;
    // A terminal that reports this run (its unique bus name).
    QString relay;
    // Processes this install belongs to: an apt run started by one of them
    // or their children is part of this job, not a new one.
    QList<uint> pids;
    QStringList retryCommand;
    QString log;
    QString partial;
    QElapsedTimer partialAge;
    QStringList pendingLines;
    bool asking = false;
    QDBusMessage ask;
    // The terminal saw a question or password prompt; apt's progress does
    // not cover it up until the terminal says it moved on.
    bool relayWaiting = false;
    // The person no longer needs it: it ended, or was taken back.
    bool cancelled = false;

    QString state() const { return props.value(QStringLiteral("state")).toString(); }
    QString source() const { return props.value(QStringLiteral("source")).toString(); }
    QString app() const { return props.value(QStringLiteral("app")).toString(); }
};

// org.wildos.Installs1 on /org/wildos/Installs: every install on the PC as
// a job, for the install card, and the calls Loomra OS's own helpers report
// through.
class Service : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.wildos.Installs1")

public:
    explicit Service(QObject *parent = nullptr);
    ~Service() override;

    bool start();

    Job *create(QVariantMap props, uint owner);
    void change(Job *job, const QVariantMap &changes);
    void appendLog(Job *job, const QString &text);
    void finish(Job *job, bool ok, const QString &message);
    // Takes a job away without a done or failed card (a cancelled install).
    void drop(Job *job);
    Job *job(const QString &id) const { return m_jobs.value(id); }
    QList<Job *> jobs() const { return m_jobs.values(); }
    // The unfinished job that pid, or one of its parents, belongs to.
    Job *jobForProcess(uint pid) const;
    // The running job a queued one waits behind.
    Job *firstActive(const Job *except) const;
    void sendToRelay(Job *job, const QString &member, const QVariantList &args);
    void watchName(const QString &name);

    // Something else keeps the service running (apt or PackageKit at work).
    void setBusyCheck(std::function<bool()> check) { m_busyCheck = std::move(check); }
    void poke();

    uint callerUid() const;
    uint callerPid() const;
    bool fromDBus() const { return calledFromDBus(); }
    const QDBusMessage &dbusMessage() const { return message(); }

public Q_SLOTS:
    Q_SCRIPTABLE JobMap Jobs();
    Q_SCRIPTABLE QString Log(const QString &id);
    Q_SCRIPTABLE void Answer(const QString &id, const QString &text);
    Q_SCRIPTABLE void Retry(const QString &id);
    Q_SCRIPTABLE void Raise(const QString &id);
    // Raise with an activation token from the click, so the window may take
    // the focus on Wayland rather than only flash in the taskbar.
    Q_SCRIPTABLE void RaiseWithToken(const QString &id, const QString &token);

    // Root only.
    Q_SCRIPTABLE QString Begin(const QVariantMap &props);
    Q_SCRIPTABLE void Update(const QString &id, const QVariantMap &props);
    Q_SCRIPTABLE void AppendLog(const QString &id, const QString &text);
    Q_SCRIPTABLE void Finish(const QString &id, bool ok, const QString &message);
    // Puts the job in waiting-input with the question as its note and
    // replies with what the person typed in the card.
    Q_SCRIPTABLE QString Ask(const QString &id, const QString &question);

Q_SIGNALS:
    Q_SCRIPTABLE void JobAdded(const QString &id, const QVariantMap &props);
    Q_SCRIPTABLE void JobChanged(const QString &id, const QVariantMap &changed);
    Q_SCRIPTABLE void JobRemoved(const QString &id);
    // Sent only to the connections that asked for Jobs() or Log() and may
    // see the job: install output can say more than the card does.
    Q_SCRIPTABLE void LogLine(const QString &id, const QString &line);
    // For the password prompt's owner (the polkit agent) to bring it forward.
    Q_SCRIPTABLE void RaiseRequested(const QString &id);
    // For a helper still running when the person asks to try again.
    Q_SCRIPTABLE void RetryRequested(const QString &id);

private:
    bool denyUnlessRoot();
    bool mayTouch(const Job *job, uint uid) const;
    bool maySee(const Job *job, uint uid) const;
    void subscribe();
    void flushLogs();
    void checkHelpers();
    void nameGone(const QString &name);
    void idleCheck();
    QVariantMap published(const Job *job) const;
    void takeLines(Job *job, const QString &text);

    QHash<QString, Job *> m_jobs;
    QHash<QString, uint> m_subscribers;
    QDBusServiceWatcher *m_names = nullptr;
    QTimer m_flush;
    QTimer m_helpers;
    QTimer m_idle;
    std::function<bool()> m_busyCheck;
    quint64 m_next = 1;
};
