#pragma once

#include <QAbstractListModel>
#include <QDateTime>
#include <QFileSystemWatcher>
#include <QTimer>
#include <QQmlEngine>
#include <QSet>

#include <functional>

// The apps someone can see in Start, with where each came from and whether
// removing it is safe. What the desktop depends on (Settings, the Store,
// Files) is protected, the same way Windows does not offer to uninstall
// Settings.
class AppsModel : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(QString filter READ filter WRITE setFilter NOTIFY filterChanged)
    // "name" (A to Z), "name-desc" (Z to A) or "date" (the app installed or
    // updated last comes first).
    Q_PROPERTY(QString sort READ sort WRITE setSort NOTIFY sortChanged)
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)
    Q_PROPERTY(QString busyId READ busyId NOTIFY busyChanged)

public:
    enum Roles {
        NameRole = Qt::UserRole + 1,
        IconRole,
        IdRole,
        SourceRole,
        PackageRole,
        CanUninstallRole,
        ChangedRole,
    };

    explicit AppsModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    QString filter() const { return m_filter; }
    void setFilter(const QString &filter);
    QString sort() const { return m_sort; }
    void setSort(const QString &sort);
    QString busyId() const { return m_busyId; }

    Q_INVOKABLE void reload();
    // withData also takes the app's settings and data, for apps in the home
    // folder; packages and Store apps leave them anyway.
    // copies picks which of an app's copies go, from copiesOf; empty
    // takes them all.
    Q_INVOKABLE void uninstall(const QString &id, bool withData = false, const QStringList &copies = {});
    // The copies of an app on this PC: "flatpak" (a Flathub copy installed
    // for this account), "system" (one installed for everyone) and "apt"
    // (the Loomra OS version). A Flathub app and its Loomra OS package share a
    // launcher, so the list shows one entry for both.
    Q_INVOKABLE QStringList copiesOf(const QString &id) const;
    // What Uninstall would move to the Trash for an app in the home folder,
    // as ~/ paths, so the dialog can show it before anything goes.
    Q_INVOKABLE QStringList homeFiles(const QString &id) const;
    Q_INVOKABLE QStringList homeData(const QString &id) const;
    Q_INVOKABLE QString nameOf(const QString &id) const;
    Q_INVOKABLE QString iconOf(const QString &id) const;
    Q_INVOKABLE bool isWindowsApp(const QString &id) const;
    Q_INVOKABLE bool canUninstall(const QString &id) const;

Q_SIGNALS:
    void filterChanged();
    void sortChanged();
    void countChanged();
    void busyChanged();
    void uninstalled(const QString &name);
    void uninstallFailed(const QString &name, const QString &reason);
    // A Windows app's own uninstaller is open in its window; the app leaves
    // the list once that finishes.
    void uninstallOpened(const QString &name);

private:
    struct App {
        QString name;
        QString icon;
        QString id;
        QString flatpak;
        bool userFlatpak = false;
        QString package;
        // The package can be removed (for a Flathub app whose launcher a
        // Loomra OS package also ships).
        bool packageRemovable = false;
        // The Flathub copies, for this account and for everyone, and their
        // app ID. A Loomra OS package's renamed launcher in
        // /usr/share/wildos/applications comes first in the search path, so
        // a Flathub copy with the same ID hides behind it: this is how the
        // list still knows it is there.
        QString flatpakId;
        bool flatpakUser = false;
        bool flatpakSystem = false;
        bool protectedApp = false;
        // Installed by its own script or as an AppImage into the home
        // folder, so it belongs to no package: its files are moved to the
        // Trash instead.
        bool homeApp = false;
        // Runs in Windows mode: Windows itself uninstalls it.
        bool windowsApp = false;
        // When it was installed or last updated, where that can be told.
        QDateTime changed;
        QStringList files;
        QStringList data;
    };

    static void findHomeFiles(App &app, const QString &entryPath, const QString &exec, const QString &icon);

    void applyFilter();
    void finishUninstall(const App &app, bool ok, const QString &reason);
    // Removes the copies left, one after another, then reports on all.
    void uninstallCopies(const App &app, QStringList left, QStringList failures);
    void uninstallFlatpak(const App &app, bool system, const std::function<void(bool, const QString &)> &done);
    void uninstallPackage(const App &app, const std::function<void(bool, const QString &)> &done);
    void uninstallWindowsApp(const App &app);
    QHash<QString, QString> desktopOwners() const;
    QSet<QString> protectedPackages() const;

    QList<App> m_all;
    QList<App> m_shown;
    QString m_filter;
    QString m_sort = QStringLiteral("name");
    QString m_busyId;
    // Windows mode writes and removes its apps' launchers there.
    QFileSystemWatcher m_launchers;
    QTimer m_reloadSoon;
};
