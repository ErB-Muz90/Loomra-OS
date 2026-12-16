#include "gallery.h"

#include "foldermodel.h"

#include <KConfigGroup>
#include <KFileMetaData/ExtractorCollection>
#include <KFileMetaData/Properties>
#include <KFileMetaData/SimpleExtractionResult>
#include <KIO/ListJob>
#include <KIO/UDSEntry>
#include <KSharedConfig>
#include <QCoreApplication>
#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QMimeDatabase>
#include <QQuickWindow>
#include <QSaveFile>
#include <QStandardPaths>
#include <QtConcurrentRun>

#include <algorithm>
#include <cmath>

namespace
{
KConfigGroup galleryGroup()
{
    return KConfigGroup(KSharedConfig::openConfig(QStringLiteral("wildosfilesrc")), QStringLiteral("Gallery"));
}

QUrl cleanUrl(const QUrl &url)
{
    if (url.isLocalFile()) {
        return QUrl::fromLocalFile(QDir::cleanPath(url.toLocalFile()));
    }
    return url.adjusted(QUrl::RemovePassword | QUrl::StripTrailingSlash | QUrl::NormalizePathSegments);
}

QString datesPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/wildos-files/gallery-dates");
}

// Formats that carry a camera date; the rest go by when they were changed.
bool mayHaveTakenDate(const QString &mime)
{
    return mime.startsWith(QLatin1String("image/")) && mime != QLatin1String("image/gif") && mime != QLatin1String("image/bmp");
}

constexpr quint32 datesVersion = 1;
}

Gallery *Gallery::instance()
{
    static Gallery *gallery = new Gallery;
    return gallery;
}

Gallery *Gallery::create(QQmlEngine *, QJSEngine *)
{
    auto gallery = instance();
    QJSEngine::setObjectOwnership(gallery, QJSEngine::CppOwnership);
    return gallery;
}

QUrl Gallery::pageUrl()
{
    return QUrl(QStringLiteral("wildos:gallery"));
}

Gallery::Gallery(QObject *parent)
    : QObject(parent)
{
    const KConfigGroup group = galleryGroup();
    if (group.hasKey("Folders")) {
        const QStringList saved = group.readEntry("Folders", QStringList());
        for (const QString &address : saved) {
            const QUrl url(address);
            if (url.isValid() && !url.isEmpty() && !m_folders.contains(url)) {
                m_folders.append(url);
            }
        }
    } else {
        const QString pictures = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
        if (!pictures.isEmpty()) {
            m_folders.append(QUrl::fromLocalFile(QDir::cleanPath(pictures)));
        }
    }
    const QUrl chosen(group.readEntry("Collection", QString()));
    if (m_folders.contains(chosen)) {
        m_collection = chosen;
    }
    m_viewMode = group.readEntry("View", QStringLiteral("large"));

    m_saveDates.setSingleShot(true);
    m_saveDates.setInterval(3000);
    connect(&m_saveDates, &QTimer::timeout, this, &Gallery::saveDates);
}

QVariantList Gallery::folders() const
{
    QVariantList list;
    const QString pictures = QDir::cleanPath(QStandardPaths::writableLocation(QStandardPaths::PicturesLocation));
    for (const QUrl &url : m_folders) {
        QString name;
        if (url.isLocalFile()) {
            const QString path = QDir::cleanPath(url.toLocalFile());
            name = path == pictures ? QCoreApplication::translate("Gallery", "Pictures") : QFileInfo(path).fileName();
            if (name.isEmpty()) {
                name = path;
            }
        } else {
            name = url.fileName().isEmpty() ? url.host() : url.fileName();
        }
        list.append(QVariantMap{{QStringLiteral("url"), url},
                                {QStringLiteral("name"), name},
                                {QStringLiteral("location"), url.toDisplayString(QUrl::PreferLocalFile)}});
    }
    return list;
}

QList<QUrl> Gallery::scanFolders() const
{
    if (!m_collection.isEmpty() && m_folders.contains(m_collection)) {
        return {m_collection};
    }
    QList<QUrl> list;
    for (const QUrl &url : m_folders) {
        const bool inside = std::any_of(m_folders.cbegin(), m_folders.cend(), [&url](const QUrl &other) {
            return other != url && other.isParentOf(url);
        });
        if (!inside) {
            list.append(url);
        }
    }
    return list;
}

void Gallery::setCollection(const QUrl &url)
{
    const QUrl chosen = m_folders.contains(url) ? url : QUrl();
    if (chosen == m_collection) {
        return;
    }
    m_collection = chosen;
    KConfigGroup group = galleryGroup();
    group.writeEntry("Collection", chosen.toString());
    group.sync();
    Q_EMIT collectionChanged();
}

void Gallery::setViewMode(const QString &mode)
{
    static const QStringList sizes{QStringLiteral("xlarge"), QStringLiteral("large"), QStringLiteral("icons"), QStringLiteral("small")};
    if (!sizes.contains(mode) || mode == m_viewMode) {
        return;
    }
    m_viewMode = mode;
    KConfigGroup group = galleryGroup();
    group.writeEntry("View", mode);
    group.sync();
    Q_EMIT viewModeChanged();
}

void Gallery::chooseFolder(QObject *window)
{
    auto *dialog = new QFileDialog(nullptr, QCoreApplication::translate("Gallery", "Add folder to Gallery"), QDir::homePath());
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setFileMode(QFileDialog::Directory);
    dialog->setOption(QFileDialog::ShowDirsOnly);
    dialog->setAcceptMode(QFileDialog::AcceptOpen);
    connect(dialog, &QFileDialog::urlsSelected, this, [this](const QList<QUrl> &urls) {
        for (const QUrl &url : urls) {
            addFolder(url);
        }
    });
    if (auto *parent = qobject_cast<QWindow *>(window)) {
        dialog->winId();
        if (dialog->windowHandle()) {
            dialog->windowHandle()->setTransientParent(parent);
        }
    }
    dialog->open();
}

bool Gallery::addFolder(const QUrl &address)
{
    if (!address.isValid() || address.isEmpty() || address.scheme() == QLatin1String("wildos") || address.scheme() == QLatin1String("trash")) {
        return false;
    }
    if (address.isLocalFile() && !QFileInfo(address.toLocalFile()).isDir()) {
        return false;
    }
    const QUrl url = cleanUrl(address);
    if (m_folders.contains(url)) {
        return false;
    }
    m_folders.append(url);
    save();
    return true;
}

void Gallery::removeFolder(const QUrl &url)
{
    if (!m_folders.removeOne(url)) {
        return;
    }
    if (m_collection == url) {
        m_collection.clear();
        KConfigGroup group = galleryGroup();
        group.writeEntry("Collection", QString());
        Q_EMIT collectionChanged();
    }
    save();
}

void Gallery::save()
{
    QStringList addresses;
    for (const QUrl &url : std::as_const(m_folders)) {
        addresses.append(url.toString());
    }
    KConfigGroup group = galleryGroup();
    group.writeEntry("Folders", addresses);
    group.sync();
    Q_EMIT foldersChanged();
}

qint64 Gallery::cachedTaken(const QString &path, qint64 modified) const
{
    const auto it = m_dates.constFind(path);
    if (it == m_dates.cend() || it->first != modified) {
        return -1;
    }
    return it->second;
}

void Gallery::storeTaken(const QHash<QString, QPair<qint64, qint64>> &found)
{
    // Dates read for a gallery closed since are dropped: the list on disk
    // was saved whole when it closed.
    if (found.isEmpty() || m_users == 0) {
        return;
    }
    m_dates.insert(found);
    m_datesDirty = true;
    m_saveDates.start();
}

void Gallery::hold()
{
    if (m_users++ == 0) {
        loadDates();
    }
}

void Gallery::release()
{
    if (m_users > 0 && --m_users == 0) {
        saveDates();
        // Nothing of the gallery stays in memory once no window shows it.
        m_dates.clear();
        m_dates.squeeze();
    }
}

void Gallery::loadDates()
{
    m_dates.clear();
    QFile file(datesPath());
    if (!file.open(QIODevice::ReadOnly)) {
        return;
    }
    QDataStream in(&file);
    quint32 version = 0;
    in >> version;
    if (version != datesVersion) {
        return;
    }
    in >> m_dates;
    if (in.status() != QDataStream::Ok) {
        m_dates.clear();
    }
}

void Gallery::saveDates()
{
    m_saveDates.stop();
    if (!m_datesDirty) {
        return;
    }
    m_datesDirty = false;
    // Forget files that have gone, so the list never grows without end.
    for (auto it = m_dates.begin(); it != m_dates.end();) {
        if (!QFileInfo::exists(it.key())) {
            it = m_dates.erase(it);
        } else {
            ++it;
        }
    }
    const QString path = datesPath();
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        return;
    }
    // Where your photos are is nobody else's business.
    file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    QDataStream out(&file);
    out << datesVersion << m_dates;
    file.commit();
}

GalleryScan::GalleryScan(const QList<QUrl> &folders, bool hidden, QObject *parent)
    : QObject(parent)
    , m_folders(folders)
    , m_hidden(hidden)
    , m_stop(std::make_shared<std::atomic_bool>(false))
{
    Gallery::instance()->hold();
}

GalleryScan::~GalleryScan()
{
    m_stop->store(true);
    if (m_job) {
        m_job->disconnect(this);
        m_job->kill();
    }
    letGo();
}

// The remembered dates are only needed while looking; a big collection's
// list is let go of as soon as every date is known.
void GalleryScan::letGo()
{
    if (m_holding) {
        m_holding = false;
        Gallery::instance()->release();
    }
}

bool GalleryScan::isMedia(const QString &mime)
{
    if (mime.startsWith(QLatin1String("video/"))) {
        return true;
    }
    // Pictures, not drawings and icons.
    return mime.startsWith(QLatin1String("image/")) && mime != QLatin1String("image/svg+xml") && mime != QLatin1String("image/svg+xml-compressed")
        && mime != QLatin1String("image/vnd.microsoft.icon") && mime != QLatin1String("image/x-icon") && mime != QLatin1String("image/x-xcf");
}

void GalleryScan::start()
{
    m_running = true;
    next();
}

void GalleryScan::next()
{
    if (m_folders.isEmpty()) {
        m_running = false;
        Q_EMIT finished();
        readDates();
        return;
    }
    m_current = m_folders.takeFirst();
    m_job = KIO::listRecursive(m_current, KIO::HideProgressInfo,
                               m_hidden ? KIO::ListJob::ListFlags(KIO::ListJob::ListFlag::IncludeHidden) : KIO::ListJob::ListFlags());
    connect(m_job, &KIO::ListJob::entries, this, &GalleryScan::onEntries);
    connect(m_job, &KJob::result, this, [this] {
        m_job = nullptr;
        // A folder that has gone or cannot be read adds nothing; the
        // rest still show.
        QMetaObject::invokeMethod(this, &GalleryScan::next, Qt::QueuedConnection);
    });
}

void GalleryScan::onEntries(KIO::Job *, const QList<KIO::UDSEntry> &entries)
{
    static const QMimeDatabase mimes;
    const QString base = m_current.path().endsWith(QLatin1Char('/')) ? m_current.path() : m_current.path() + QLatin1Char('/');
    KFileItemList items;
    for (const KIO::UDSEntry &entry : entries) {
        if (entry.isDir()) {
            continue;
        }
        const QString relative = entry.stringValue(KIO::UDSEntry::UDS_NAME);
        if (relative.isEmpty() || relative.startsWith(QStringLiteral("$RECYCLE.BIN/"), Qt::CaseInsensitive)
            || relative.contains(QStringLiteral("/$RECYCLE.BIN/"), Qt::CaseInsensitive)) {
            continue;
        }
        const QString leaf = relative.mid(relative.lastIndexOf(QLatin1Char('/')) + 1);
        // By name only: nothing is opened while listing thousands of files.
        const QString mime = mimes.mimeTypeForFile(leaf, QMimeDatabase::MatchExtension).name();
        if (!isMedia(mime)) {
            continue;
        }
        QUrl url = m_current;
        url.setPath(base + relative);
        KIO::UDSEntry copy = entry;
        copy.replace(KIO::UDSEntry::UDS_NAME, leaf);
        copy.replace(KIO::UDSEntry::UDS_MIME_TYPE, mime);
        // A deep listing writes the folders into the shown name too.
        if (copy.contains(KIO::UDSEntry::UDS_DISPLAY_NAME)) {
            const QString shown = copy.stringValue(KIO::UDSEntry::UDS_DISPLAY_NAME);
            copy.replace(KIO::UDSEntry::UDS_DISPLAY_NAME, shown.mid(shown.lastIndexOf(QLatin1Char('/')) + 1));
        }
        const KFileItem item(copy, url, false, false);
        items.append(item);
        if (url.isLocalFile() && mayHaveTakenDate(mime)) {
            const qint64 modified = entry.numberValue(KIO::UDSEntry::UDS_MODIFICATION_TIME, 0);
            const QString path = url.toLocalFile();
            if (Gallery::instance()->cachedTaken(path, modified) < 0) {
                m_pending.append({path, modified, mime});
            }
        }
    }
    if (!items.isEmpty()) {
        Q_EMIT found(items);
    }
}

// The camera's own date, as Windows sorts Gallery by date taken. Read once
// per photo on one worker thread and remembered; photos without one keep
// the date they were changed.
void GalleryScan::readDates()
{
    if (m_pending.isEmpty()) {
        letGo();
        return;
    }
    const QList<Pending> pending = std::exchange(m_pending, {});
    auto stop = m_stop;
    QPointer<GalleryScan> self(this);
    (void)QtConcurrent::run([pending, stop, self] {
        KFileMetaData::ExtractorCollection collection;
        QHash<QString, QPair<qint64, qint64>> batch;
        auto send = [&batch, self] {
            QMetaObject::invokeMethod(qApp, [self, batch] {
                Gallery::instance()->storeTaken(batch);
                if (!self) {
                    return;
                }
                QHash<QUrl, qint64> dates;
                for (auto it = batch.cbegin(); it != batch.cend(); ++it) {
                    if (it->second > 0) {
                        dates.insert(QUrl::fromLocalFile(it.key()), it->second);
                    }
                }
                if (!dates.isEmpty()) {
                    Q_EMIT self->taken(dates);
                }
            });
            batch.clear();
        };
        for (const Pending &p : pending) {
            if (stop->load()) {
                break;
            }
            KFileMetaData::SimpleExtractionResult result(p.path, p.mime, KFileMetaData::ExtractionResult::ExtractMetaData);
            const auto extractors = collection.fetchExtractors(p.mime);
            for (KFileMetaData::Extractor *extractor : extractors) {
                extractor->extract(&result);
            }
            const auto properties = result.properties();
            QDateTime when = properties.value(KFileMetaData::Property::PhotoDateTimeOriginal).toDateTime();
            if (!when.isValid()) {
                when = properties.value(KFileMetaData::Property::ImageDateTime).toDateTime();
            }
            batch.insert(p.path, {p.modified, when.isValid() ? when.toSecsSinceEpoch() : 0});
            if (batch.size() >= 200) {
                send();
            }
        }
        if (!batch.isEmpty()) {
            send();
        }
        QMetaObject::invokeMethod(qApp, [self] {
            if (self) {
                self->letGo();
            }
        });
    });
}

GalleryLayout::GalleryLayout(QObject *parent)
    : QAbstractListModel(parent)
{
    // Many changes arrive together (a batch of photos, a resize); the
    // layout is worked out once they have.
    m_relayout.setSingleShot(true);
    m_relayout.setInterval(0);
    connect(&m_relayout, &QTimer::timeout, this, &GalleryLayout::relayout);
}

void GalleryLayout::setFolder(FolderModel *folder)
{
    if (folder == m_folder) {
        return;
    }
    if (m_folder) {
        m_folder->disconnect(this);
    }
    m_folder = folder;
    if (m_folder) {
        connect(m_folder, &QAbstractItemModel::modelReset, this, &GalleryLayout::relayout);
        connect(m_folder, &QAbstractItemModel::rowsInserted, &m_relayout, qOverload<>(&QTimer::start));
        connect(m_folder, &QAbstractItemModel::rowsRemoved, &m_relayout, qOverload<>(&QTimer::start));
    }
    relayout();
    Q_EMIT folderChanged();
}

void GalleryLayout::setColumns(int columns)
{
    columns = std::max(1, columns);
    if (columns != m_columns) {
        m_columns = columns;
        relayout();
    }
}

void GalleryLayout::setHeaderHeight(qreal height)
{
    if (!qFuzzyCompare(height, m_headerHeight)) {
        m_headerHeight = height;
        relayout();
    }
}

void GalleryLayout::setRowHeight(qreal height)
{
    if (!qFuzzyCompare(height, m_rowHeight)) {
        m_rowHeight = height;
        relayout();
    }
}

void GalleryLayout::relayout()
{
    m_relayout.stop();
    QList<Row> rows;
    QVariantList timeline;
    const int count = m_folder ? m_folder->rowCount() : 0;
    int headers = 0;
    int start = 0;
    while (start < count) {
        const QString group = m_folder->index(start).data(FolderModel::GroupRole).toString();
        const int rank = m_folder->groupRankAt(start);
        int end = start + 1;
        while (end < count && m_folder->groupRankAt(end) == rank) {
            ++end;
        }
        Row header;
        header.header = true;
        header.title = group;
        header.first = start;
        header.count = end - start;
        header.headers = headers;
        timeline.append(QVariantMap{{QStringLiteral("title"), group},
                                    {QStringLiteral("year"), rank / 12},
                                    {QStringLiteral("month"), rank % 12 + 1},
                                    {QStringLiteral("row"), int(rows.size())},
                                    {QStringLiteral("y"), (rows.size() - headers) * m_rowHeight + headers * m_headerHeight}});
        rows.append(header);
        ++headers;
        for (int first = start; first < end; first += m_columns) {
            Row tiles;
            tiles.first = first;
            tiles.count = std::min(m_columns, end - first);
            tiles.headers = headers;
            rows.append(tiles);
        }
        start = end;
    }
    beginResetModel();
    m_rows = rows;
    m_timeline = timeline;
    endResetModel();
    Q_EMIT layoutChanged();
}

int GalleryLayout::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_rows.size());
}

QHash<int, QByteArray> GalleryLayout::roleNames() const
{
    return {
        {HeaderRole, "header"},
        {TitleRole, "title"},
        {FirstRole, "first"},
        {CountRole, "count"},
    };
}

QVariant GalleryLayout::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_rows.size()) {
        return {};
    }
    const Row &row = m_rows.at(index.row());
    switch (role) {
    case HeaderRole:
        return row.header;
    case TitleRole:
        return row.title;
    case FirstRole:
        return row.first;
    case CountRole:
        return row.count;
    }
    return {};
}

qreal GalleryLayout::contentHeight() const
{
    return yOf(int(m_rows.size()));
}

int GalleryLayout::rowForItem(int item) const
{
    // Rows are in item order: a binary search over the tile rows.
    auto it = std::upper_bound(m_rows.cbegin(), m_rows.cend(), item, [](int value, const Row &row) {
        return value < row.first;
    });
    while (it != m_rows.cbegin()) {
        --it;
        if (!it->header && item >= it->first && item < it->first + it->count) {
            return int(it - m_rows.cbegin());
        }
        if (!it->header) {
            break;
        }
    }
    return -1;
}

qreal GalleryLayout::yOf(int row) const
{
    if (row <= 0 || m_rows.isEmpty()) {
        return 0;
    }
    if (row >= m_rows.size()) {
        const Row &last = m_rows.last();
        const int headers = last.headers + (last.header ? 1 : 0);
        return (m_rows.size() - headers) * m_rowHeight + headers * m_headerHeight;
    }
    const int headers = m_rows.at(row).headers;
    return (row - headers) * m_rowHeight + headers * m_headerHeight;
}

QList<int> GalleryLayout::itemsIn(qreal x, qreal y, qreal width, qreal height, qreal cellWidth, qreal tileWidth) const
{
    QList<int> items;
    if (m_rows.isEmpty() || cellWidth <= 0) {
        return items;
    }
    const int firstColumn = std::max(0, int(std::floor(x / cellWidth)));
    const int lastColumn = int(std::floor((x + width) / cellWidth));
    // The rows from the first that reaches y; heights are fixed, so the
    // search is by position.
    int lo = 0;
    int hi = int(m_rows.size());
    while (lo < hi) {
        const int mid = (lo + hi) / 2;
        const qreal bottom = yOf(mid) + (m_rows.at(mid).header ? m_headerHeight : m_rowHeight);
        if (bottom <= y) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    for (int i = lo; i < m_rows.size() && yOf(i) < y + height; ++i) {
        const Row &row = m_rows.at(i);
        if (row.header) {
            continue;
        }
        for (int c = firstColumn; c <= lastColumn && c < row.count; ++c) {
            // The gap between tiles is not part of either.
            if (c * cellWidth + tileWidth < x) {
                continue;
            }
            items.append(row.first + c);
        }
    }
    return items;
}

QVariantMap GalleryLayout::item(int row) const
{
    QVariantMap map;
    if (!m_folder || row < 0 || row >= m_folder->rowCount()) {
        return map;
    }
    const QModelIndex at = m_folder->index(row);
    const auto roles = m_folder->roleNames();
    for (auto it = roles.cbegin(); it != roles.cend(); ++it) {
        map.insert(QString::fromLatin1(it.value()), at.data(it.key()));
    }
    return map;
}
