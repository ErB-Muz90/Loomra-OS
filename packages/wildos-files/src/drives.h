#pragma once

#include <QList>
#include <QObject>
#include <QSet>
#include <QString>
#include <QUrl>
#include <QVariantMap>

struct Drive {
    QString udi;
    QString name;
    QString themeIcon;
    QString lineIcon;
    QString mountPath;
    // What kind of drive it is, as a chip on its card: "Encrypted" for a
    // Loomra OS disk or a USB stick behind LUKS, "Windows" for NTFS,
    // "Removable".
    QString chip;
    bool mounted = false;
    bool removable = false;
    bool system = false;
    // Plugged in but with nothing readable on it: it can only be formatted.
    bool blank = false;
    qint64 total = 0;
    qint64 free = -1;
    // A network drive the person mapped: the share's address. Its udi is
    // "network:" and the address.
    QUrl url;
    // A mapped SMB share's own folder, ~/Network/<share> (<server>), where
    // it is mounted so every app can open it, or a cloud drive's folder in
    // Home. Empty for other kinds of address, which open through KIO.
    QString folder;
    // "cloud" for a cloud drive (udi "cloud:<remote>"), "phone" for a phone
    // or tablet plugged in by USB, which opens at url through KIO's mtp:/ or
    // afc:/. Empty for everything else.
    QString kind;

    // Where opening the drive goes; empty while it is not mounted.
    QUrl target() const
    {
        if (!folder.isEmpty()) {
            return mounted ? QUrl::fromLocalFile(folder) : QUrl();
        }
        if (!url.isEmpty()) {
            return url;
        }
        return mounted ? QUrl::fromLocalFile(mountPath) : QUrl();
    }
};

// The drives a person would recognise, labelled as ThisComputer.dc.html
// does: the system disk is "Loomra OS", the Windows system partition is
// "Windows (C:)", others go by their label or size.
// Boot, swap, loop and other plumbing mounts never appear, except a disc
// image the person opened.
class Drives : public QObject
{
    Q_OBJECT

public:
    static Drives *instance();

    QList<Drive> list() const;
    // The drive a local path lives on, for breadcrumbs and properties.
    Drive driveFor(const QString &path) const;
    void mount(const QString &udi);
    void eject(const QString &udi);
    // Disc images (.iso) open as a drive, as on Windows: attached read
    // only, listed with the drives while attached, and gone when ejected.
    // mounted() follows with imageUdi(path) once it can be opened.
    static bool isDiscImage(const QString &path);
    static QString imageUdi(const QString &path) { return QStringLiteral("image:") + path; }
    void mountImage(const QString &path);
    // Free space changes without any device event; this reads it again.
    void refresh() { m_dirty = true; }

    // Network drives, as Windows maps them: shares on another computer or a
    // NAS, listed with the drives until they are disconnected. Kept in
    // wildosfilesrc.
    QList<QUrl> networkDrives() const;
    // What an address the person typed means: { ok, url, name, message }.
    // Takes \\nas\Media, //nas/Media, nas/Media or smb://nas/Media.
    static QVariantMap checkNetworkAddress(const QString &text);
    // Adds the share and returns its address, or an empty one when the
    // address is not one.
    QUrl mapNetworkDrive(const QString &text);
    void disconnectNetworkDrive(const QUrl &url);
    static QString networkUdi(const QUrl &url);
    // Whether a share becomes a real folder (SMB by name or IPv4 address)
    // and which folder that is.
    static bool isFolderShare(const QUrl &url);
    static QString shareFolder(const QUrl &url);
    // An smb:// address inside a mapped share, as its folder: KIO never
    // opens a mapped drive, so its password is asked for once, by Files,
    // and not again by KIO each time (#207). Empty when no mapped drive
    // holds it; when one does but is not connected, udi says which.
    QString mappedFolder(const QUrl &url, QString *udi) const;
    // Mounts a share at its folder through data/network-drive: with the
    // user name and password given, else the ones kept for it, else as a
    // guest. Ends in shareResult; once connected the share is mapped.
    void connectShare(const QUrl &url, const QString &user = QString(), const QString &password = QString());

Q_SIGNALS:
    void changed();
    void mounted(const QString &udi, const QString &path);
    void failed(const QString &message);
    // Opening a blank drive: Files offers to format it, as Windows does.
    void needsFormat(const QString &udi, const QString &name);
    // How connecting a share went: "connected" (folder is where it is),
    // "password" (it needs a user name and password, or they were wrong)
    // or "failed" (message says why; empty when the person cancelled).
    void shareResult(const QUrl &url, const QString &state, const QString &message, const QString &folder);

private:
    explicit Drives(QObject *parent = nullptr);
    void watch(const QString &udi);
    QList<Drive> scan() const;
    void mountImageBlock(const QString &path, const QString &block, int tries);

    // How data/network-drive is asked to connect a share, in the order
    // tried: the details it keeps, the wallet's, a guest, the person's.
    enum class Attempt { Kept, Wallet, Guest, Typed };
    void runShareHelper(const QUrl &url, const QString &user, const QString &password, Attempt attempt);
    void tryWallet(const QUrl &url);
    void saveNetworkDrives(const QList<QUrl> &urls);
    // Takes a drive off the list, once it is disconnected.
    void forgetNetworkDrive(const QUrl &url);
    void shareDone(const QUrl &url, int code, const QString &folder, bool typed);
    void adoptShares();

    mutable QList<Drive> m_cache;
    mutable bool m_dirty = true;
    // Shares being opened from This computer or the sidebar: the folder
    // opens once they are connected.
    QSet<QUrl> m_opening;
    QSet<QUrl> m_connecting;
    // Tried when Files starts: nothing is said if they don't connect.
    QSet<QUrl> m_quiet;
};
