#include "usermeta.h"

#include <KFileMetaData/UserMetaData>
#include <QCollator>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QSet>

#include <sys/xattr.h>

using KFileMetaData::UserMetaData;

namespace
{
const QString titleKey = QStringLiteral("dublincore.title");
const QString authorsKey = QStringLiteral("dublincore.creator");

// user.xdg.tags is a comma separated list, so a comma can't be part of a
// tag; Windows separates tags with semicolons as they are typed.
QString cleanTag(const QString &tag)
{
    QString clean = tag;
    clean.replace(QLatin1Char(','), QLatin1Char(' '));
    clean.replace(QLatin1Char(';'), QLatin1Char(' '));
    return clean.simplified();
}

QStringList sorted(QStringList list)
{
    QCollator collator;
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    std::sort(list.begin(), list.end(), collator);
    return list;
}
}

UserMetaWatch *UserMetaWatch::instance()
{
    static auto *watch = new UserMetaWatch;
    return watch;
}

UserMeta::UserMeta(QObject *parent)
    : QObject(parent)
{
    connect(UserMetaWatch::instance(), &UserMetaWatch::written, this, [this](const QList<QUrl> &urls) {
        for (const QUrl &url : urls) {
            if (m_urls.contains(url)) {
                reload();
                return;
            }
        }
    });
}

void UserMeta::setUrls(const QList<QUrl> &urls)
{
    if (urls == m_urls) {
        return;
    }
    m_urls = urls;
    Q_EMIT urlsChanged();
    reload();
}

void UserMeta::reload()
{
    m_supported = !m_urls.isEmpty();
    m_canEdit = m_supported;
    m_reason.clear();
    m_title.clear();
    m_authors.clear();
    m_comment.clear();
    m_tags.clear();
    m_rating = 0;
    m_mixed.clear();

    bool first = true;
    QSet<QString> common;
    for (const QUrl &url : std::as_const(m_urls)) {
        if (!url.isLocalFile()) {
            m_supported = false;
            m_canEdit = false;
            m_reason = QCoreApplication::translate("UserMeta", "Tags, ratings and comments can only be kept on items stored on this computer.");
            break;
        }
        const QString path = url.toLocalFile();
        const UserMetaData data(path);
        if (!data.isSupported()) {
            m_supported = false;
            m_canEdit = false;
            m_reason = QCoreApplication::translate("UserMeta", "This drive can't keep tags, ratings or comments. Drives formatted as FAT32 or exFAT, and network folders, have nowhere to store them.");
            break;
        }
        if (m_canEdit && !QFileInfo(path).isWritable()) {
            m_canEdit = false;
            m_reason = m_urls.size() == 1 ? QCoreApplication::translate("UserMeta", "You can't change this item, so its tags and rating can't be changed either.")
                                          : QCoreApplication::translate("UserMeta", "You can't change some of these items, so their tags and ratings can't be changed either.");
        }
        const QString title = data.attribute(titleKey);
        const QString authors = data.attribute(authorsKey);
        const QString comment = data.userComment();
        const int stars = starsFromRating(data.rating());
        const QStringList tags = data.tags();
        if (first) {
            m_title = title;
            m_authors = authors;
            m_comment = comment;
            m_rating = stars;
            common = QSet<QString>(tags.cbegin(), tags.cend());
            first = false;
            continue;
        }
        auto differ = [this](QString &kept, const QString &value, const QString &field) {
            if (kept != value && !m_mixed.contains(field)) {
                m_mixed.append(field);
                kept.clear();
            }
        };
        differ(m_title, title, QStringLiteral("title"));
        differ(m_authors, authors, QStringLiteral("authors"));
        differ(m_comment, comment, QStringLiteral("comment"));
        if (m_rating != stars) {
            m_rating = -1;
        }
        common &= QSet<QString>(tags.cbegin(), tags.cend());
    }
    if (!m_supported) {
        m_title.clear();
        m_authors.clear();
        m_comment.clear();
        m_rating = 0;
        m_mixed.clear();
        common.clear();
    }
    m_tags = sorted(QStringList(common.cbegin(), common.cend()));
    Q_EMIT changed();
}

bool UserMeta::write(const std::function<int(const QString &path)> &change)
{
    if (!m_canEdit) {
        return false;
    }
    int error = UserMetaData::NoError;
    for (const QUrl &url : std::as_const(m_urls)) {
        const int result = change(url.toLocalFile());
        if (result != UserMetaData::NoError) {
            error = result;
        }
    }
    reload();
    Q_EMIT UserMetaWatch::instance()->written(m_urls);
    if (error == UserMetaData::NoSpace || error == UserMetaData::ValueTooBig) {
        Q_EMIT failed(QCoreApplication::translate("UserMeta", "That is too long to keep with the file. Try something shorter."));
    } else if (error != UserMetaData::NoError) {
        Q_EMIT failed(QCoreApplication::translate("UserMeta", "The details couldn't be saved."));
    }
    return error == UserMetaData::NoError;
}

bool UserMeta::setText(const QString &field, const QString &value)
{
    const QString text = field == QLatin1String("comment") ? value.trimmed() : value.simplified();
    if (field == QLatin1String("comment")) {
        return write([&text](const QString &path) {
            return int(UserMetaData(path).setUserComment(text));
        });
    }
    const QString key = field == QLatin1String("title") ? titleKey : field == QLatin1String("authors") ? authorsKey : QString();
    if (key.isEmpty()) {
        return false;
    }
    return write([&key, &text](const QString &path) {
        return int(UserMetaData(path).setAttribute(key, text));
    });
}

bool UserMeta::setRating(int stars)
{
    stars = qBound(0, stars, 5);
    return write([stars](const QString &path) {
        return int(UserMetaData(path).setRating(stars * 2));
    });
}

bool UserMeta::addTag(const QString &tag)
{
    const QString clean = cleanTag(tag);
    if (clean.isEmpty()) {
        return false;
    }
    return write([&clean](const QString &path) {
        UserMetaData data(path);
        QStringList tags = data.tags();
        for (const QString &t : std::as_const(tags)) {
            if (t.compare(clean, Qt::CaseInsensitive) == 0) {
                return int(UserMetaData::NoError);
            }
        }
        tags.append(clean);
        return int(data.setTags(tags));
    });
}

bool UserMeta::removeTag(const QString &tag)
{
    return write([&tag](const QString &path) {
        UserMetaData data(path);
        QStringList tags = data.tags();
        if (tags.removeAll(tag) == 0) {
            return int(UserMetaData::NoError);
        }
        return int(data.setTags(tags));
    });
}

QStringList UserMeta::knownTags() const
{
    if (m_urls.isEmpty() || !m_urls.constFirst().isLocalFile()) {
        return {};
    }
    const QDir folder = QFileInfo(m_urls.constFirst().toLocalFile()).absoluteDir();
    QSet<QString> found;
    // A huge folder is sampled, not read whole: this runs as the tag box
    // opens.
    const QStringList names = folder.entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden);
    int read = 0;
    for (const QString &name : names) {
        if (++read > 3000) {
            break;
        }
        const QStringList tags = brief(folder.filePath(name)).tags;
        for (const QString &t : tags) {
            found.insert(t);
        }
    }
    return sorted(QStringList(found.cbegin(), found.cend()));
}

UserMeta::Brief UserMeta::brief(const QString &path)
{
    Brief b;
    const QByteArray name = QFile::encodeName(path);
    char buffer[4096];
    ssize_t size = ::getxattr(name.constData(), "user.xdg.tags", buffer, sizeof(buffer));
    if (size > 0) {
        const QStringList tags = QString::fromUtf8(buffer, size).split(QLatin1Char(','), Qt::SkipEmptyParts);
        for (const QString &t : tags) {
            const QString clean = t.trimmed();
            if (!clean.isEmpty() && !b.tags.contains(clean)) {
                b.tags.append(clean);
            }
        }
        b.tags = sorted(b.tags);
    } else if (size < 0 && errno == ERANGE) {
        b.tags = UserMetaData(path).tags();
    }
    size = ::getxattr(name.constData(), "user.baloo.rating", buffer, sizeof(buffer) - 1);
    if (size > 0) {
        b.stars = starsFromRating(QByteArray(buffer, size).trimmed().toInt());
    }
    return b;
}
