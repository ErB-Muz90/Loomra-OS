#pragma once

#include <QDBusConnection>
#include <QDBusContext>
#include <QHash>
#include <QObject>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

class Installs;

// org.wildos.InstallsTray on the session bus, for the taskbar's install
// ring (wildos-branding, org.wildos.installs). The name is only held while
// the card is hidden and something is still installing, so the ring watches
// the name and asks for State only then.
class InstallsTray : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.wildos.InstallsTray")

public:
    explicit InstallsTray(Installs *installs);

    static constexpr const char *serviceName = "org.wildos.InstallsTray";
    static constexpr const char *objectPath = "/org/wildos/InstallsTray";

public Q_SLOTS:
    // JSON: {app, state, progress (0 to 1, or -1), right, count}
    Q_SCRIPTABLE QString State();
    // The ring was clicked: the card comes back.
    Q_SCRIPTABLE void Show();

private:
    Installs *m_installs;
};

// The install card's side of org.wildos.Installs1 (the root wildos-installs
// service on the system bus, which sees every install on the PC). Jobs
// started by this account, and system jobs (owner 0), are shown; other
// accounts' are not.
//
// A job is only shown once it has run for a moment, so the many tiny
// installs a script or an app's setup makes never flash a card: one that
// finishes within that moment shows only its Done card, and only when it
// installed an app that can be opened. Hide sends the card to the ring on
// the taskbar; it comes back by itself when an install is done or has
// failed. Several installs share one card. Done closes by itself after a
// few seconds; Failed waits to be closed.
class Installs : public QObject
{
    Q_OBJECT

    // The jobs on the card, in the order they started: maps of the
    // service's properties (app, icon, desktopId, state, progress, left,
    // right, note, stages as [{title, state}], stageHint, retryable,
    // queuedBehind) plus id and, for a queued job, behindApp.
    Q_PROPERTY(QVariantList jobs READ jobs NOTIFY jobsChanged)
    // The job the details, the log and the ring follow: the one running.
    Q_PROPERTY(QString current READ current NOTIFY jobsChanged)
    // The card is on the screen.
    Q_PROPERTY(bool shown READ shown NOTIFY shownChanged)
    // The card was sent to the taskbar.
    Q_PROPERTY(bool hidden READ hidden NOTIFY shownChanged)
    Q_PROPERTY(bool details READ details WRITE setDetails NOTIFY detailsChanged)
    // The current job's installer text so far.
    Q_PROPERTY(QString log READ log NOTIFY logChanged)

public:
    explicit Installs(QObject *parent = nullptr);

    static constexpr const char *serviceName = "org.wildos.Installs";
    static constexpr const char *objectPath = "/org/wildos/Installs";
    static constexpr const char *interfaceName = "org.wildos.Installs1";

    QVariantList jobs() const;
    QString current() const;
    bool shown() const;
    bool hidden() const { return m_hidden && !cardJobs().isEmpty(); }
    bool details() const { return m_details; }
    void setDetails(bool on);
    QString log() const;

    // Whether the ring on the taskbar should show.
    bool inTray() const;
    QVariantMap trayState() const;

    // In the session service: follows the system bus and serves the ring.
    void watch();

    Q_INVOKABLE void hide();
    Q_INVOKABLE void show();
    // Close on a Done or Failed card.
    Q_INVOKABLE void close(const QString &id);
    Q_INVOKABLE void open(const QString &id);
    Q_INVOKABLE void retry(const QString &id);
    Q_INVOKABLE void answer(const QString &id, const QString &text);
    // Brings the password prompt the install is waiting on forward.
    Q_INVOKABLE void raise(const QString &id);
    Q_INVOKABLE void copyLog();

Q_SIGNALS:
    void jobsChanged();
    void shownChanged();
    void detailsChanged();
    void logChanged();
    // An installer stopped to ask something while the card is on screen:
    // the card opens its details and takes the keyboard for the answer.
    void questionAsked(const QString &id);

private Q_SLOTS:
    void onJobAdded(const QString &id, const QVariantMap &props);
    void onJobChanged(const QString &id, const QVariantMap &changed);
    void onJobRemoved(const QString &id);
    void onLogLine(const QString &id, const QString &line);

private:
    struct Job {
        QString id;
        QVariantMap props;
        QString log;
        bool logAsked = false;
        // Past the first moment, or finished as an app: on the card.
        bool announced = false;
        // Closed by the person, or a quiet finish: never shown again.
        bool closed = false;
        // Gone from the service; kept while its card is still up.
        bool removed = false;
        // Which Done the close timer is for, so one from before a retry
        // does nothing.
        int doneTicket = 0;
    };

    static QVariantMap normalise(const QVariantMap &props);
    static bool finished(const QString &state);
    static bool waiting(const QString &state);
    bool ours(const QVariantMap &props) const;
    Job *find(const QString &id);
    const Job *find(const QString &id) const;
    QList<const Job *> cardJobs() const;
    const Job *currentJob() const;
    void readJobs();
    void announce(const QString &id);
    void stateChanged(Job &job, const QString &before);
    void closeWhenDone(Job &job);
    void tidy();
    void changed();
    void fetchLog(const QString &id);
    QDBusMessage call(const QString &method) const;
    void updateTray();

    QDBusConnection m_bus;
    QList<Job> m_jobs;
    bool m_hidden = false;
    bool m_details = false;
    bool m_wasShown = false;
    bool m_trayHeld = false;
    bool m_watching = false;
    InstallsTray *m_tray = nullptr;
};
