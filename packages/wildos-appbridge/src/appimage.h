#pragma once

#include <QJsonObject>
#include <QObject>
#include <QQmlEngine>
#include <QQuickWindow>
#include <QRectF>
#include <QString>
#include <QTemporaryDir>
#include <functional>
#include <memory>

// What an AppImage says about itself, read from the file system packed
// inside it without running any of it: its launcher (.desktop) and icon.
struct AppImageInfo {
    QString path;
    // 1 (an ISO image), 2 (squashfs after the runtime) or 0 when the file
    // carries no AppImage mark.
    int type = 0;
    bool elf = false;
    quint16 machine = 0;
    // Its own launcher name without .desktop, or one made from the file
    // name; the installed launcher and icon are named after it.
    QString id;
    QString name;
    // The name as written, untranslated: the installed copy's file name,
    // which stays the same whatever language the PC is in.
    QString plainName;
    QString version;
    // The packed launcher's [Desktop Entry] lines, as written.
    QStringList entryLines;
    QString exec;
    // The icon taken out of it, in the reader's temporary folder.
    QString iconFile;

    QJsonObject toJson() const;
};

namespace AppImageFiles
{
// Reads the AppImage at path, taking its launcher and icon out into dir.
AppImageInfo read(const QString &path, const QString &dir);
bool canRunHere(const AppImageInfo &info);
// Whether AppImages can mount themselves here (FUSE 2); without it they
// are told to unpack themselves into a temporary folder instead.
bool fuseWorks();

// The installed copy, launcher and icon of an app by its id.
struct Installed {
    QString launcher;
    QString file;
    QString version;
    bool exists() const { return !launcher.isEmpty(); }
};
Installed installed(const QString &id);

// Copies the AppImage into ~/Applications, gives it a launcher in Start and
// its icon, and removes an older version of the same app. Returns an empty
// string on success, or what went wrong.
QString install(const AppImageInfo &info, const std::function<void(int)> &progress, QString *installedFile = nullptr);

QString applicationsFolder();

// Whether path is the copy an installed app's Start entry runs.
bool isInstalledCopy(const QString &path);
// Starts an AppImage, unpacking itself when FUSE can't mount it.
void run(const QString &program);

// The program itself when it may run; otherwise a copy in the cache folder
// that may, for a drive formatted for Windows or a file the person can't
// mark as a program. Empty when neither works.
QString runnablePath(const QString &program);

// "app.AppImage, from your Downloads folder", for a setup window.
QString placeText(const QString &path);
}

// The AppImage installer window: a Windows style setup for an AppImage.
class AppImageSetup : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    // reading, ask, installing, done, failed or cannot
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)
    Q_PROPERTY(QString appName READ appName NOTIFY infoChanged)
    Q_PROPERTY(QString version READ version NOTIFY infoChanged)
    Q_PROPERTY(QString iconUrl READ iconUrl NOTIFY infoChanged)
    Q_PROPERTY(QString fromText READ fromText CONSTANT)
    // An earlier copy of the same app is installed; installedVersion is
    // its version when it said.
    Q_PROPERTY(bool installed READ installed NOTIFY infoChanged)
    Q_PROPERTY(QString installedVersion READ installedVersion NOTIFY infoChanged)
    Q_PROPERTY(bool sameVersion READ sameVersion NOTIFY infoChanged)
    // The file opened is the installed copy itself.
    Q_PROPERTY(bool isInstalledCopy READ isInstalledCopy NOTIFY infoChanged)
    Q_PROPERTY(bool safeBox READ safeBox CONSTANT)
    Q_PROPERTY(int progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(QString message READ message NOTIFY stateChanged)

public:
    explicit AppImageSetup(QObject *parent = nullptr);

    // Set before QML first asks for the singleton.
    static void setFile(const QString &path, bool safeBox);

    QString state() const { return m_state; }
    QString appName() const { return m_info.name; }
    QString version() const { return m_info.version; }
    QString iconUrl() const;
    QString fromText() const;
    bool installed() const { return m_installed.exists(); }
    QString installedVersion() const { return m_installed.version; }
    bool sameVersion() const;
    bool isInstalledCopy() const;
    bool safeBox() const { return m_safeBox; }
    int progress() const { return m_progress; }
    QString message() const { return m_message; }

    Q_INVOKABLE void install();
    Q_INVOKABLE void runOnce();
    Q_INVOKABLE void runInSafeBox();
    Q_INVOKABLE void openApp();
    Q_INVOKABLE void close();
    Q_INVOKABLE void setDialogGeometry(QQuickWindow *window, const QRectF &rect, qreal radius);

Q_SIGNALS:
    void stateChanged();
    void infoChanged();
    void progressChanged();

private:
    void setState(const QString &state, const QString &message = {});

    static QString s_path;
    static bool s_safeBox;

    QString m_path;
    bool m_safeBox = false;
    std::unique_ptr<QTemporaryDir> m_dir;
    AppImageInfo m_info;
    AppImageFiles::Installed m_installed;
    QString m_installedFile;
    QString m_state = QStringLiteral("reading");
    QString m_message;
    int m_progress = 0;
};
