#pragma once

#include <QObject>
#include <QQmlEngine>
#include <QSize>
#include <QStringList>

// The pictures a picture saver drifts through: every wallpaper that comes
// with Loomra OS (what Settings > Background lists), only the one on the
// desktop now, or the pictures in a folder of the person's own. Wallpaper
// packages hold the same photo at many sizes; the one nearest the screen's
// is taken.
class PictureList : public QObject
{
    Q_OBJECT
    QML_ELEMENT

    // "wallpapers", "current" or "folder".
    Q_PROPERTY(QString source READ source WRITE setSource NOTIFY sourceChanged)
    Q_PROPERTY(QString folder READ folder WRITE setFolder NOTIFY sourceChanged)
    Q_PROPERTY(QSize screenSize READ screenSize WRITE setScreenSize NOTIFY sourceChanged)
    // file:// addresses, shuffled for a folder, in Settings' order otherwise.
    Q_PROPERTY(QStringList pictures READ pictures NOTIFY picturesChanged)

public:
    explicit PictureList(QObject *parent = nullptr);

    QString source() const { return m_source; }
    void setSource(const QString &source);
    QString folder() const { return m_folder; }
    void setFolder(const QString &folder);
    QSize screenSize() const { return m_screenSize; }
    void setScreenSize(const QSize &size);
    QStringList pictures() const { return m_pictures; }

Q_SIGNALS:
    void sourceChanged();
    void picturesChanged();

private:
    void refresh();
    QString pick(const QString &path) const;
    QStringList wallpapers() const;
    QString currentWallpaper() const;
    QStringList folderPictures() const;

    QString m_source = QStringLiteral("wallpapers");
    QString m_folder;
    QSize m_screenSize = QSize(1920, 1080);
    QStringList m_pictures;
    bool m_pending = false;
};
