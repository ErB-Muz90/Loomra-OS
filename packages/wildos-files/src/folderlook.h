#pragma once

#include <QObject>
#include <QQmlEngine>
#include <QUrl>
#include <QVariantList>

// Properties > Customise for a folder, as Windows has it: what the folder
// is optimised for (the view template), the picture shown on its large
// icon and the icon itself. The icon is KDE's own Icon= in the folder's
// .directory, which Dolphin honours too; the picture is a hidden copy in
// the folder (.folder.jpg and the like), named in the same .directory, so
// it travels with the folder. Changes wait for apply(), Properties' OK.
class FolderLook : public QObject
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(QUrl url READ url WRITE setUrl NOTIFY urlChanged)
    // A folder on this computer the person can change.
    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(QString kind READ kind WRITE setKind NOTIFY changed)
    Q_PROPERTY(bool subfolders READ subfolders WRITE setSubfolders NOTIFY changed)
    // What the folder will look like once applied: the picture's address
    // and the icon's theme name or image path, empty for the defaults.
    Q_PROPERTY(QUrl picture READ picture NOTIFY changed)
    Q_PROPERTY(QString icon READ icon NOTIFY changed)

public:
    explicit FolderLook(QObject *parent = nullptr);

    QUrl url() const { return m_url; }
    void setUrl(const QUrl &url);
    bool available() const { return m_available; }
    QString kind() const { return m_kind; }
    void setKind(const QString &kind);
    bool subfolders() const { return m_subfolders; }
    void setSubfolders(bool on);
    QUrl picture() const;
    QString icon() const { return m_icon; }

    // Opens a file chooser for a picture; the one chosen waits for apply().
    Q_INVOKABLE void choosePicture();
    Q_INVOKABLE void restorePicture();
    Q_INVOKABLE void setIcon(const QString &icon);
    Q_INVOKABLE void browseIcon();
    Q_INVOKABLE void restoreIcon();
    // Folder icons from the icon theme, for the icon picker.
    Q_INVOKABLE QStringList themeIcons() const;
    Q_INVOKABLE void apply();

    // The picture a folder shows on its large icon, if it has one: read
    // from its .directory, which most folders don't have.
    static QString pictureFor(const QString &folder);

Q_SIGNALS:
    void urlChanged();
    void changed();
    void failed(const QString &message);

private:
    QString chooseImage(const QString &title) const;

    QUrl m_url;
    bool m_available = false;
    QString m_kind;
    bool m_subfolders = false;
    QString m_savedKind;
    bool m_savedSubfolders = false;
    // The picture: the folder's own copy, or a file chosen and not yet
    // copied in.
    QString m_picture;
    QString m_savedPicture;
    QString m_icon;
    QString m_savedIcon;
};

// Tells open folders that a folder's icon or picture changed: the change
// is inside that folder, which the folder showing it does not watch.
class FolderLookWatch : public QObject
{
    Q_OBJECT

public:
    static FolderLookWatch *instance();

Q_SIGNALS:
    void changed(const QUrl &folder);
};
