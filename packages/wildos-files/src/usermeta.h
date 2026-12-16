#pragma once

#include <QObject>
#include <functional>
#include <QQmlEngine>
#include <QStringList>
#include <QUrl>

// Title, authors, tags, rating and comments a person gives a file, as
// Windows has them in the details pane and on Properties > Details. They
// are kept the freedesktop way, in the file's extended attributes
// (user.xdg.tags, user.baloo.rating, user.xdg.comment and Dublin Core for
// title and authors), so Dolphin and Baloo see the same ones.
class UserMeta : public QObject
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(QList<QUrl> urls READ urls WRITE setUrls NOTIFY urlsChanged)
    // Whether every selected item is on a drive that can keep them.
    Q_PROPERTY(bool supported READ supported NOTIFY changed)
    Q_PROPERTY(bool canEdit READ canEdit NOTIFY changed)
    // Why they can't be changed, when they can't.
    Q_PROPERTY(QString reason READ reason NOTIFY changed)
    Q_PROPERTY(QString title READ title NOTIFY changed)
    Q_PROPERTY(QString authors READ authors NOTIFY changed)
    Q_PROPERTY(QString comment READ comment NOTIFY changed)
    // The tags every selected item has.
    Q_PROPERTY(QStringList tags READ tags NOTIFY changed)
    // Stars, 0 to 5; -1 when the selected items differ.
    Q_PROPERTY(int rating READ rating NOTIFY changed)
    // The text fields whose value differs across the selection.
    Q_PROPERTY(QStringList mixed READ mixed NOTIFY changed)

public:
    explicit UserMeta(QObject *parent = nullptr);

    QList<QUrl> urls() const { return m_urls; }
    void setUrls(const QList<QUrl> &urls);
    bool supported() const { return m_supported; }
    bool canEdit() const { return m_canEdit; }
    QString reason() const { return m_reason; }
    QString title() const { return m_title; }
    QString authors() const { return m_authors; }
    QString comment() const { return m_comment; }
    QStringList tags() const { return m_tags; }
    int rating() const { return m_rating; }
    QStringList mixed() const { return m_mixed; }

    // field: "title", "authors" or "comment". Every selected item gets it.
    Q_INVOKABLE bool setText(const QString &field, const QString &value);
    Q_INVOKABLE bool setRating(int stars);
    Q_INVOKABLE bool addTag(const QString &tag);
    Q_INVOKABLE bool removeTag(const QString &tag);
    // Tags already used on items in the selection's folder, for completing
    // what is being typed.
    Q_INVOKABLE QStringList knownTags() const;
    Q_INVOKABLE void reload();

    // For the folder listing: one file's tags and stars, read straight
    // from its attributes. Cheap (two getxattr calls), but still kept off
    // the listing itself.
    struct Brief {
        QStringList tags;
        int stars = 0;
    };
    static Brief brief(const QString &path);
    static int starsFromRating(int rating) { return (qBound(0, rating, 10) + 1) / 2; }

Q_SIGNALS:
    void urlsChanged();
    void changed();
    void failed(const QString &message);

private:
    bool write(const std::function<int(const QString &path)> &change);

    QList<QUrl> m_urls;
    bool m_supported = false;
    bool m_canEdit = false;
    QString m_reason;
    QString m_title;
    QString m_authors;
    QString m_comment;
    QStringList m_tags;
    int m_rating = 0;
    QStringList m_mixed;
};

// Tells every open folder when Files has changed an item's tags or rating:
// the folder watch does not see attribute changes as a change to the item.
class UserMetaWatch : public QObject
{
    Q_OBJECT

public:
    static UserMetaWatch *instance();

Q_SIGNALS:
    void written(const QList<QUrl> &urls);
};
