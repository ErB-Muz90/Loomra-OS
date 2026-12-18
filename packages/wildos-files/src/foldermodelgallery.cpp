// Gallery's side of FolderModel: the collection's pictures and videos as one
// list, newest first by the date they were taken, in a group for each
// month.

#include "foldermodel.h"
#include "regionlocale.h"

#include "format.h"
#include "gallery.h"
#include "settings.h"

#include <KCoreDirLister>
#include <KDirNotify>
#include <KIO/ListJob>
#include <KIO/UDSEntry>
#include <QCoreApplication>
#include <QDBusConnection>
#include <QDateTime>
#include <QLocale>
#include <QMimeDatabase>

#include <algorithm>

namespace
{
bool showingGallery(const QUrl &url)
{
    return url == Gallery::pageUrl();
}

bool inCollection(const QUrl &url)
{
    const QList<QUrl> folders = Gallery::instance()->scanFolders();
    return std::any_of(folders.cbegin(), folders.cend(), [&url](const QUrl &folder) {
        return folder == url.adjusted(QUrl::StripTrailingSlash) || folder.isParentOf(url);
    });
}
}

int FolderModel::groupRankAt(int row) const
{
    return row >= 0 && row < m_rows.size() ? m_rows.at(row).groupRank : 0;
}

void FolderModel::watchGallery()
{
    if (m_galleryWatched) {
        return;
    }
    m_galleryWatched = true;
    // Photos arrive in batches of a few hundred; the list is put together
    // again a few times a second at most while they do.
    m_galleryFlush.setSingleShot(true);
    m_galleryFlush.setInterval(400);
    connect(&m_galleryFlush, &QTimer::timeout, this, [this] {
        if (showingGallery(m_url)) {
            rebuild();
        }
    });
    auto gallery = Gallery::instance();
    auto again = [this] {
        if (showingGallery(m_url)) {
            startGallery();
        }
    };
    connect(gallery, &Gallery::foldersChanged, this, again);
    connect(gallery, &Gallery::collectionChanged, this, again);
    connect(Settings::instance(), &Settings::showHiddenChanged, this, again);
    connect(gallery, &Gallery::viewModeChanged, this, [this] {
        if (showingGallery(m_url)) {
            Q_EMIT viewModeChanged();
        }
    });
    // Files deleted, renamed or added by Files or any other KIO app, so the
    // gallery keeps up without watching thousands of folders.
    auto notify = new OrgKdeKDirNotifyInterface(QString(), QString(), QDBusConnection::sessionBus(), this);
    connect(notify, &OrgKdeKDirNotifyInterface::FilesRemoved, this, &FolderModel::galleryRemoved);
    connect(notify, &OrgKdeKDirNotifyInterface::FileRenamed, this, &FolderModel::galleryRenamed);
    connect(notify, &OrgKdeKDirNotifyInterface::FileRenamedWithLocalPath, this, [this](const QString &from, const QString &to, const QString &) {
        galleryRenamed(from, to);
    });
    connect(notify, &OrgKdeKDirNotifyInterface::FileMoved, this, &FolderModel::galleryRenamed);
    connect(notify, &OrgKdeKDirNotifyInterface::FilesAdded, this, &FolderModel::galleryAdded);
}

void FolderModel::startGallery()
{
    watchGallery();
    delete m_gallery;
    m_galleryFlush.stop();
    m_base.clear();
    rebuild();
    m_gallery = new GalleryScan(Gallery::instance()->scanFolders(), Settings::instance()->showHidden(), this);
    connect(m_gallery, &GalleryScan::found, this, &FolderModel::addGalleryItems);
    connect(m_gallery, &GalleryScan::taken, this, &FolderModel::applyTaken);
    connect(m_gallery, &GalleryScan::finished, this, [this] {
        m_galleryFlush.stop();
        rebuild();
        setLoading(false);
    });
    setLoading(true);
    m_gallery->start();
}

void FolderModel::addGalleryItems(const KFileItemList &items)
{
    if (!showingGallery(m_url)) {
        return;
    }
    const Gallery *gallery = Gallery::instance();
    m_base.reserve(m_base.size() + items.size());
    for (const KFileItem &item : items) {
        Entry e = makeEntry(item);
        // Nothing reads the listing's own record again; with tens of
        // thousands of photos it is most of the memory they take.
        e.item = KFileItem();
        if (item.isLocalFile()) {
            const qint64 taken = gallery->cachedTaken(item.localPath(), e.modified);
            if (taken > 0) {
                e.col2Key = taken;
                e.col2 = Format::date(QDateTime::fromSecsSinceEpoch(taken));
            }
        }
        m_base.append(e);
    }
    // The first pictures show straight away; the rest join them in batches.
    if (m_rows.isEmpty()) {
        rebuild();
    } else if (!m_galleryFlush.isActive()) {
        m_galleryFlush.start();
    }
}

void FolderModel::applyTaken(const QHash<QUrl, qint64> &dates)
{
    bool any = false;
    for (Entry &e : m_base) {
        const auto it = dates.constFind(e.url);
        if (it != dates.cend() && *it != e.col2Key) {
            e.col2Key = *it;
            e.col2 = Format::date(QDateTime::fromSecsSinceEpoch(*it));
            any = true;
        }
    }
    if (any && !m_galleryFlush.isActive()) {
        m_galleryFlush.start();
    }
}

void FolderModel::galleryRows(QList<Entry> &rows) const
{
    rows.reserve(m_base.size());
    QHash<int, QString> months;
    for (const Entry &base : m_base) {
        if (!matchesSearch(base)) {
            continue;
        }
        rows.append(base);
        Entry &e = rows.last();
        if (e.col2Key <= 0) {
            e.groupRank = 0;
            e.group = QCoreApplication::translate("FolderModel", "Date unknown");
            continue;
        }
        const QDate day = QDateTime::fromSecsSinceEpoch(e.col2Key).toLocalTime().date();
        e.groupRank = day.year() * 12 + day.month() - 1;
        auto month = months.find(e.groupRank);
        if (month == months.end()) {
            // "December 2026", as Gallery heads each month on Windows.
            month = months.insert(e.groupRank, QStringLiteral("%1 %2").arg(QLocale(QCoreApplication::translate("Format", "en_GB", "locale for day and month names")).standaloneMonthName(day.month()), QString::number(day.year())));
        }
        e.group = *month;
    }
    std::stable_sort(rows.begin(), rows.end(), [this](const Entry &a, const Entry &b) {
        if (a.col2Key != b.col2Key) {
            return a.col2Key > b.col2Key;
        }
        return m_collator.compare(a.name, b.name) < 0;
    });
}

void FolderModel::galleryRemoved(const QStringList &urls)
{
    if (!showingGallery(m_url) || m_base.isEmpty()) {
        return;
    }
    QList<QUrl> gone;
    for (const QString &address : urls) {
        gone.append(QUrl(address).adjusted(QUrl::StripTrailingSlash));
    }
    QList<QUrl> removed;
    m_base.removeIf([&gone, &removed](const Entry &e) {
        const bool out = std::any_of(gone.cbegin(), gone.cend(), [&e](const QUrl &url) {
            return url == e.url || url.isParentOf(e.url);
        });
        if (out) {
            removed.append(e.url);
        }
        return out;
    });
    if (removed.size() > 50) {
        rebuild();
        return;
    }
    for (const QUrl &url : std::as_const(removed)) {
        removeUrl(url);
    }
}

void FolderModel::galleryRenamed(const QString &fromAddress, const QString &toAddress)
{
    if (!showingGallery(m_url)) {
        return;
    }
    const QUrl from = QUrl(fromAddress).adjusted(QUrl::StripTrailingSlash);
    const QUrl to = QUrl(toAddress).adjusted(QUrl::StripTrailingSlash);
    const bool folderMoved = std::any_of(m_base.cbegin(), m_base.cend(), [&from](const Entry &e) {
        return from.isParentOf(e.url);
    });
    if (folderMoved) {
        // A whole folder of photos renamed or moved: looked through again.
        startGallery();
        return;
    }
    const qsizetype before = m_base.size();
    m_base.removeIf([&from](const Entry &e) {
        return e.url == from;
    });
    if (m_base.size() != before) {
        removeUrl(from);
    }
    if (to.isLocalFile() && inCollection(to)) {
        static const QMimeDatabase mimes;
        const QString mime = mimes.mimeTypeForFile(to.fileName(), QMimeDatabase::MatchExtension).name();
        if (GalleryScan::isMedia(mime) && (Settings::instance()->showHidden() || !to.fileName().startsWith(QLatin1Char('.')))) {
            KFileItem item(to, mime);
            addGalleryItems({item});
        }
    }
}

void FolderModel::galleryAdded(const QString &folderAddress)
{
    const QUrl folder(folderAddress);
    if (!showingGallery(m_url) || !inCollection(folder)) {
        return;
    }
    // Only the folder that changed is listed, not the whole collection.
    auto job = KIO::listDir(folder, KIO::HideProgressInfo,
                            Settings::instance()->showHidden() ? KIO::ListJob::ListFlags(KIO::ListJob::ListFlag::IncludeHidden) : KIO::ListJob::ListFlags());
    const QUrl base = folder.adjusted(QUrl::StripTrailingSlash);
    connect(job, &KIO::ListJob::entries, this, [this, base](KIO::Job *, const QList<KIO::UDSEntry> &entries) {
        if (!showingGallery(m_url)) {
            return;
        }
        static const QMimeDatabase mimes;
        QSet<QUrl> known;
        KFileItemList items;
        for (const KIO::UDSEntry &entry : entries) {
            const QString name = entry.stringValue(KIO::UDSEntry::UDS_NAME);
            if (entry.isDir() || name == QLatin1String(".") || name == QLatin1String("..")) {
                continue;
            }
            const QString mime = mimes.mimeTypeForFile(name, QMimeDatabase::MatchExtension).name();
            if (!GalleryScan::isMedia(mime)) {
                continue;
            }
            if (known.isEmpty()) {
                for (const Entry &e : std::as_const(m_base)) {
                    known.insert(e.url);
                }
            }
            QUrl url = base;
            url.setPath(base.path() + QLatin1Char('/') + name);
            if (known.contains(url)) {
                continue;
            }
            KIO::UDSEntry copy = entry;
            copy.replace(KIO::UDSEntry::UDS_MIME_TYPE, mime);
            items.append(KFileItem(copy, url, false, false));
        }
        if (!items.isEmpty()) {
            addGalleryItems(items);
        }
    });
}
