#pragma once

#include <QHash>
#include <QList>
#include <QMutex>
#include <QObject>
#include <QPair>
#include <QSet>
#include <QStringList>
#include <QThread>

// Flatpak sources through libflatpak. Apps go into the user's own
// installation: no password is needed, and the Flathub remote is added there
// the first time the Store runs. Other sources someone adds in the Store's
// Settings go into the same installation, so they reach that person's
// account alone and never what Loomra OS itself installs. Apps someone put in
// the installation everyone shares (Discover and the flatpak command do by
// default) are only updated there, never installed.
//
// The work runs on three threads, each with its own FlatpakInstallation, so
// none waits on another: one keeps the catalogue and the update list fresh,
// one answers app pages (permissions and download sizes), and one installs.
// libflatpak takes the repository locks that make this safe, the same ones
// that let two flatpak commands run at once.
class FlatpakWorker;

// What installing an app would download, from a transaction resolved and
// then stopped before it fetches anything.
struct FlatpakPlan {
    qint64 total = -1;
    qint64 shared = -1;
    QString runtime;
    // Room it takes once unpacked, which is what has to be free.
    qint64 installed = -1;
};
Q_DECLARE_METATYPE(FlatpakPlan)

// The remote the Store sets up itself, and the one an app comes from when
// it is in several.
inline constexpr char flathubRemote[] = "flathub";

// One app to install in a shared transaction: the job, where it comes from
// and its ref there (a beta source's refs end in /beta, not /stable).
struct FlatpakInstallJob {
    int job = 0;
    QString remote;
    QString ref;
};
using FlatpakBatch = QList<FlatpakInstallJob>;

// A source of apps as its .flatpakrepo and its configuration describe it.
struct FlatpakSource {
    QString name;
    QString title;
    QString url;
    QString homepage;
    QString comment;
    bool enabled = true;
    bool flathub = false;
};
Q_DECLARE_METATYPE(FlatpakSource)
using FlatpakSources = QList<FlatpakSource>;

// An installed app with a newer version in the source it came from, in the
// person's own installation or in the one everyone on the PC shares. Apps
// the Store's catalogues don't list are named and drawn from what the app
// itself installed.
struct FlatpakUpdate {
    QString id;
    QString ref;
    QString origin;
    QString originTitle;
    bool system = false;
    QString name;
    QString icon;
    qint64 size = -1;
};
Q_DECLARE_METATYPE(FlatpakUpdate)
using FlatpakUpdates = QList<FlatpakUpdate>;

// Each enabled source with a catalogue on disk and that catalogue's folder,
// Flathub first, which is the order an app's sources are offered in.
using RemoteDirs = QList<QPair<QString, QString>>;

// The error both backends finish a job with when it was cancelled, so the
// Store can tell a cancel from a failure.
inline constexpr char cancelledMarker[] = "cancelled";

class FlatpakBackend : public QObject
{
    Q_OBJECT

public:
    explicit FlatpakBackend(QObject *parent = nullptr);
    ~FlatpakBackend() override;

    void start();
    // Each pair is a job and the app ref it installs; they share one
    // transaction, so a runtime two of them need is fetched once.
    void install(const FlatpakBatch &jobs);
    void uninstall(int job, const QString &ref);
    // system updates the installation everyone shares, which asks for the
    // administrator password through Flatpak's own helper.
    void update(int job, const QStringList &refs, bool system = false);
    // Stops the transaction the job is in, at once, from this thread.
    void cancel(int job);
    void fetchDetails(const QString &appId, const QString &remote, const QString &ref);
    void refreshAppstream();
    // Sources. data is a .flatpakrepo already checked by Sources; adding
    // fetches the new source's catalogue at once, which is also when its
    // signing key is first tried, and takes the source away again if that
    // fails. Removing can uninstall the apps that came from it first.
    void addSource(const QString &name, const QByteArray &data);
    void setSourceEnabled(const QString &name, bool enabled);
    void removeSource(const QString &name, bool uninstallApps);
    // Reads the sources again, for a change made outside the Store.
    void refreshSources();
    // A .flatpakref or .flatpak file someone opened. Local jobs have
    // negative numbers, so the Catalog's queue never mistakes them for its
    // own; they report through progress() and finished() like the rest.
    void installFile(int job, const QString &path, bool bundle);

    RemoteDirs appstreamDirs() const { return m_appstreamDirs; }
    FlatpakSources sources() const { return m_sources; }
    // The source each installed app came from, by app ID.
    QHash<QString, QString> origins() const { return m_origins; }
    // Each installed app's full ref, whose branch depends on the source.
    QHash<QString, QString> installedRefs() const { return m_installedRefs; }
    QSet<QString> installed() const { return m_installed; }
    // Apps with an update, by app ID: the person's own copies, and the
    // copies installed for everyone.
    QSet<QString> updates() const { return m_updates; }
    QSet<QString> systemUpdates() const { return m_systemUpdates; }
    FlatpakUpdates pendingUpdates() const { return m_pending; }
    QHash<QString, qint64> installedSizes() const { return m_sizes; }
    // When each installed version arrived, and what each update downloads.
    QHash<QString, qint64> updatedTimes() const { return m_updated; }
    QHash<QString, qint64> updateSizes() const { return m_updateSizes; }
    bool isReady() const { return m_ready; }
    // Seeds the installed list from the last run until the real one is in.
    void seedInstalled(const QSet<QString> &apps);

    static QString userDataDir();

Q_SIGNALS:
    void appstreamChanged();
    void installedChanged();
    void updatesChanged();
    // detail names a shared runtime while it downloads, with its size.
    void progress(int job, int percent, const QString &status, const QString &detail, qint64 done, qint64 total);
    void finished(int job, bool ok, const QString &error);
    // remote is empty when the metadata came from the installed app.
    void metadataReady(const QString &appId, const QString &remote, const QString &metadata);
    void planReady(const QString &appId, const QString &remote, const FlatpakPlan &plan);
    void unavailable(const QString &reason);
    // A check asked for with refreshAppstream() is over.
    void refreshFinished(bool ok);
    void sourcesChanged();
    // op is add, enable, disable or remove; error is ready to show.
    void sourceFinished(const QString &op, const QString &name, bool ok, const QString &error);

    // Internal, queued to the workers.
    void requestStart();
    void requestInstall(const FlatpakBatch &jobs);
    void requestUninstall(int job, const QString &ref);
    void requestUpdate(int job, const QStringList &refs, bool system);
    void requestDetails(const QString &appId, const QString &remote, const QString &ref);
    void requestAddSource(const QString &name, const QByteArray &data);
    void requestSourceEnabled(const QString &name, bool enabled);
    void requestRemoveSource(const QString &name, bool uninstallApps);
    void requestSources();
    void requestCheck();
    void requestUpdateCheck();
    void requestInstallFile(int job, const QString &path, bool bundle);

private:
    void checkUpdatesSoon();

    QThread m_catalogueThread;
    QThread m_detailsThread;
    QThread m_installThread;
    FlatpakWorker *m_catalogue = nullptr;
    FlatpakWorker *m_details = nullptr;
    FlatpakWorker *m_installer = nullptr;
    RemoteDirs m_appstreamDirs;
    FlatpakSources m_sources;
    QHash<QString, QString> m_origins;
    QHash<QString, QString> m_installedRefs;
    QSet<QString> m_installed;
    QSet<QString> m_updates;
    QSet<QString> m_systemUpdates;
    FlatpakUpdates m_pending;
    QHash<QString, qint64> m_sizes;
    QHash<QString, qint64> m_updated;
    QHash<QString, qint64> m_updateSizes;
    bool m_ready = false;
    bool m_updateCheckQueued = false;
};

class FlatpakWorker : public QObject
{
    Q_OBJECT

public:
    explicit FlatpakWorker(const char *role);
    ~FlatpakWorker() override;

    // Called from the window's thread while a transaction runs on this one.
    void cancel(int job);

public Q_SLOTS:
    void start();
    void install(const FlatpakBatch &jobs);
    void uninstall(int job, const QString &ref);
    void update(int job, const QStringList &refs, bool system);
    void installFile(int job, const QString &path, bool bundle);
    void details(const QString &appId, const QString &remote, const QString &ref);
    bool appstream(bool force);
    void check();
    void checkUpdates();
    void addSource(const QString &name, const QByteArray &data);
    void setSourceEnabled(const QString &name, bool enabled);
    void removeSource(const QString &name, bool uninstallApps);
    void rereadSources();

Q_SIGNALS:
    void appstreamReady(const RemoteDirs &dirs);
    void sourcesListed(const FlatpakSources &sources);
    void sourceFinished(const QString &op, const QString &name, bool ok, const QString &error);
    void installedListed(const QStringList &apps, const QHash<QString, qint64> &sizes, const QHash<QString, qint64> &updated,
                         const QHash<QString, QString> &origins, const QHash<QString, QString> &refs);
    void updatesListed(const FlatpakUpdates &updates);
    void progress(int job, int percent, const QString &status, const QString &detail, qint64 done, qint64 total);
    void finished(int job, bool ok, const QString &error);
    void metadataReady(const QString &appId, const QString &remote, const QString &metadata);
    void planReady(const QString &appId, const QString &remote, const FlatpakPlan &plan);
    void unavailable(const QString &reason);
    void checked(bool ok);

private:
    enum class Op { Install, Uninstall, Update, InstallRefFile, InstallBundle };
    bool ensureInstallation();
    // The installation everyone on the PC shares, opened on first use.
    // Reading it needs no password; changing it goes through Flatpak's
    // system helper, which asks polkit.
    bool ensureSystem();
    void listUpdates(struct _FlatpakInstallation *installation, bool system, FlatpakUpdates &out);
    void listInstalled();
    void listSources();
    // Enabled sources that list their apps, Flathub first.
    QStringList enabledRemotes();
    void runTransaction(const QList<int> &jobs, Op op, const QStringList &refs, const QStringList &remotes = {}, bool system = false);
    bool plan(const QString &appId, const QString &remote, const QString &ref);
    QHash<QString, qint64> updateSizes(struct _FlatpakInstallation *installation, const QStringList &refs);

    const char *m_role;
    struct _FlatpakInstallation *m_installation = nullptr;
    struct _FlatpakInstallation *m_system = nullptr;
    // Which change to the sources this worker's installation has seen.
    int m_remotesSeen = 0;
    // The catalogues last announced, so a check that changes nothing says
    // nothing.
    RemoteDirs m_announced;
    bool m_announcedOnce = false;
    QMutex m_runningMutex;
    QList<int> m_runningJobs;
    struct _GCancellable *m_cancellable = nullptr;
};
