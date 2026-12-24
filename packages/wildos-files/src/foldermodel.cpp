#include "foldermodel.h"
#include "regionlocale.h"

#include "clouddrives.h"
#include "drives.h"
#include "fileops.h"
#include "folderlook.h"
#include "format.h"
#include "gallery.h"
#include "home.h"
#include "searchengine.h"
#include "settings.h"
#include "usermeta.h"

#include <KCoreDirLister>
#include <KDesktopFile>
#include <KFileMetaData/ExtractorCollection>
#include <KFileMetaData/Properties>
#include <KFileMetaData/SimpleExtractionResult>
#include <KIO/ListJob>
#include <KIO/PreviewJob>
#include <KIO/UDSEntry>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFontMetricsF>
#include <QImageReader>
#include <QLocale>
#include <QMimeDatabase>
#include <QPointer>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QtConcurrentRun>

#include <algorithm>
#include <cmath>

namespace
{
enum Kind { FolderKind, BinKind, ComputerKind };

QString homePath()
{
    return QDir::homePath();
}

bool isBin(const QUrl &url)
{
    return url.scheme() == QStringLiteral("trash");
}

// kio-admin's address for a folder opened as an administrator.
bool isAdmin(const QUrl &url)
{
    return url.scheme() == QStringLiteral("admin");
}

bool isComputer(const QUrl &url)
{
    return url == FolderModel::computerUrl();
}

bool isHome(const QUrl &url)
{
    return url == Home::pageUrl();
}

bool isGallery(const QUrl &url)
{
    return url == Gallery::pageUrl();
}

// The home folder goes by its own name, as the user folder does on
// Windows; "Home" is the page of recent and favourite files.
QString homeName()
{
    return QDir::home().dirName();
}

// The columns that can be added to Details, in the order they are offered.
const char *const extraIds[] = {"created", "dimensions", "length", "authors", "tags", "rating"};

QString extraTitle(const QString &id)
{
    if (id == QLatin1String("created")) {
        return QCoreApplication::translate("FolderModel", "Date created");
    }
    if (id == QLatin1String("dimensions")) {
        return QCoreApplication::translate("FolderModel", "Dimensions");
    }
    if (id == QLatin1String("length")) {
        return QCoreApplication::translate("FolderModel", "Length");
    }
    if (id == QLatin1String("authors")) {
        return QCoreApplication::translate("FolderModel", "Authors");
    }
    if (id == QLatin1String("tags")) {
        return QCoreApplication::translate("FolderModel", "Tags");
    }
    if (id == QLatin1String("rating")) {
        return QCoreApplication::translate("FolderModel", "Rating");
    }
    return QString();
}

// Hours, minutes and seconds, the way Windows writes a song's length.
QString duration(qint64 seconds)
{
    return QStringLiteral("%1:%2:%3")
        .arg(seconds / 3600, 2, 10, QLatin1Char('0'))
        .arg((seconds / 60) % 60, 2, 10, QLatin1Char('0'))
        .arg(seconds % 60, 2, 10, QLatin1Char('0'));
}

bool isDocument(const QString &mime)
{
    return mime == QLatin1String("application/pdf") || mime == QLatin1String("application/epub+zip") || mime == QLatin1String("application/msword")
        || mime.startsWith(QLatin1String("application/vnd.oasis.opendocument")) || mime.startsWith(QLatin1String("application/vnd.openxmlformats-officedocument"))
        || mime.startsWith(QLatin1String("application/vnd.ms-"));
}

// File Explorer's groups for Date modified, oldest first; the rank orders
// them.
QString dateGroup(qint64 seconds, int *rank)
{
    const QDate today = QDate::currentDate();
    const QDate day = seconds > 0 ? QDateTime::fromSecsSinceEpoch(seconds).toLocalTime().date() : QDate();
    const int firstDay = int(RegionLocale::time().firstDayOfWeek());
    const QDate weekStart = today.addDays(-((today.dayOfWeek() - firstDay + 7) % 7));
    if (day.isValid() && day >= today) {
        *rank = 7;
        return QCoreApplication::translate("FolderModel", "Today");
    }
    if (day.isValid() && day == today.addDays(-1)) {
        *rank = 6;
        return QCoreApplication::translate("FolderModel", "Yesterday");
    }
    if (day.isValid() && day >= weekStart) {
        *rank = 5;
        return QCoreApplication::translate("FolderModel", "Earlier this week");
    }
    if (day.isValid() && day >= weekStart.addDays(-7)) {
        *rank = 4;
        return QCoreApplication::translate("FolderModel", "Last week");
    }
    if (day.isValid() && day.year() == today.year() && day.month() == today.month()) {
        *rank = 3;
        return QCoreApplication::translate("FolderModel", "Earlier this month");
    }
    const QDate lastMonth = today.addMonths(-1);
    if (day.isValid() && day.year() == lastMonth.year() && day.month() == lastMonth.month()) {
        *rank = 2;
        return QCoreApplication::translate("FolderModel", "Last month");
    }
    if (day.isValid() && day.year() == today.year()) {
        *rank = 1;
        return QCoreApplication::translate("FolderModel", "Earlier this year");
    }
    *rank = 0;
    return QCoreApplication::translate("FolderModel", "A long time ago");
}

// File Explorer's size groups, smallest first.
QString sizeGroup(qint64 bytes, int *rank)
{
    constexpr qint64 kb = 1024;
    constexpr qint64 mb = 1024 * kb;
    constexpr qint64 gb = 1024 * mb;
    if (bytes <= 0) {
        *rank = 0;
        return QCoreApplication::translate("FolderModel", "Empty");
    }
    if (bytes < 16 * kb) {
        *rank = 1;
        return QCoreApplication::translate("FolderModel", "Tiny (under 16 KB)");
    }
    if (bytes < mb) {
        *rank = 2;
        return QCoreApplication::translate("FolderModel", "Small (16 KB to 1 MB)");
    }
    if (bytes < 128 * mb) {
        *rank = 3;
        return QCoreApplication::translate("FolderModel", "Medium (1 to 128 MB)");
    }
    if (bytes < gb) {
        *rank = 4;
        return QCoreApplication::translate("FolderModel", "Large (128 MB to 1 GB)");
    }
    if (bytes < 4 * gb) {
        *rank = 5;
        return QCoreApplication::translate("FolderModel", "Huge (1 to 4 GB)");
    }
    *rank = 6;
    return QCoreApplication::translate("FolderModel", "Gigantic (over 4 GB)");
}

// File Explorer's name groups: digits, three runs of letters, the rest.
QString nameGroup(const QString &name, int *rank)
{
    const QString plain = name.normalized(QString::NormalizationForm_D);
    const QChar first = plain.isEmpty() ? QChar() : plain.at(0).toUpper();
    if (first.isDigit()) {
        *rank = 0;
        return QStringLiteral("0 - 9");
    }
    if (first >= QLatin1Char('A') && first <= QLatin1Char('H')) {
        *rank = 1;
        return QStringLiteral("A - H");
    }
    if (first >= QLatin1Char('I') && first <= QLatin1Char('P')) {
        *rank = 2;
        return QStringLiteral("I - P");
    }
    if (first >= QLatin1Char('Q') && first <= QLatin1Char('Z')) {
        *rank = 3;
        return QStringLiteral("Q - Z");
    }
    *rank = 4;
    return QCoreApplication::translate("FolderModel", "Other");
}

bool isUnder(const QString &path, const QString &root)
{
    return path == root || path.startsWith(root.endsWith(QLatin1Char('/')) ? root : root + QLatin1Char('/'));
}

// Shows a folder path the way a person thinks of it: inside Home it
// starts at Home, anywhere else at the drive it is on. Never a bare "/".
QString friendlyPath(const QString &path)
{
    const QString home = homePath();
    if (isUnder(path, home)) {
        return homeName() + path.mid(home.size());
    }
    const Drive drive = Drives::instance()->driveFor(path);
    const QString root = drive.mountPath == QStringLiteral("/") ? QString() : drive.mountPath;
    return drive.name + path.mid(root.size());
}

bool previewable(const QMimeType &mime)
{
    static const QStringList supported = KIO::PreviewJob::supportedMimeTypes();
    static QSet<QString> exact;
    static QStringList wildcards;
    if (exact.isEmpty()) {
        for (const QString &type : supported) {
            if (type.endsWith(QStringLiteral("/*"))) {
                wildcards.append(type.left(type.size() - 1));
            } else {
                exact.insert(type);
            }
        }
    }
    if (exact.contains(mime.name())) {
        return true;
    }
    for (const QString &prefix : std::as_const(wildcards)) {
        if (mime.name().startsWith(prefix)) {
            return true;
        }
    }
    const auto parents = mime.allAncestors();
    for (const QString &parent : parents) {
        if (exact.contains(parent)) {
            return true;
        }
    }
    return false;
}
}

QUrl FolderModel::computerUrl()
{
    return QUrl(QStringLiteral("wildos:computer"));
}

QUrl FolderModel::binUrl()
{
    return QUrl(QStringLiteral("trash:/"));
}

QUrl FolderModel::homeUrl()
{
    return Home::pageUrl();
}

FolderModel::FolderModel(QObject *parent)
    : QAbstractListModel(parent)
    , m_lister(new KCoreDirLister(this))
{
    m_collator.setLocale(RegionLocale::collation());
    m_collator.setNumericMode(true);
    m_collator.setCaseSensitivity(Qt::CaseInsensitive);

    m_lister->setAutoErrorHandlingEnabled(false);
    m_lister->setShowHiddenFiles(Settings::instance()->showHidden());
    connect(m_lister, &KCoreDirLister::started, this, [this] {
        setLoading(true);
    });
    connect(m_lister, &KCoreDirLister::completed, this, &FolderModel::onCompleted);
    connect(m_lister, &KCoreDirLister::canceled, this, [this] {
        setLoading(false);
    });
    connect(m_lister, &KCoreDirLister::clear, this, [this] {
        // Gallery's rows come from its own look through the collection.
        if (isGallery(m_url)) {
            return;
        }
        m_base.clear();
        rebuild();
    });
    connect(m_lister, &KCoreDirLister::newItems, this, &FolderModel::onNewItems);
    connect(m_lister, &KCoreDirLister::itemsDeleted, this, &FolderModel::onItemsDeleted);
    connect(m_lister, &KCoreDirLister::refreshItems, this, &FolderModel::onRefreshItems);
    connect(UserMetaWatch::instance(), &UserMetaWatch::written, this, &FolderModel::onUserMetaWritten);
    connect(FolderLookWatch::instance(), &FolderLookWatch::changed, this, [this](const QUrl &folder) {
        const QUrl url = folder.adjusted(QUrl::StripTrailingSlash);
        for (const Entry &e : std::as_const(m_base)) {
            if (e.url.adjusted(QUrl::StripTrailingSlash) == url) {
                KFileItem fresh(e.url);
                fresh.refresh();
                onRefreshItems({{e.item, fresh}});
                return;
            }
        }
    });
    connect(m_lister, &KCoreDirLister::jobError, this, &FolderModel::onJobError);
    connect(m_lister, &KCoreDirLister::redirection, this, [this](const QUrl &, const QUrl &to) {
        m_url = to;
        Q_EMIT urlChanged();
        Q_EMIT viewModeChanged();
    });

    auto settings = Settings::instance();
    connect(settings, &Settings::showHiddenChanged, this, [this] {
        m_lister->setShowHiddenFiles(Settings::instance()->showHidden());
        m_lister->emitChanges();
    });
    connect(settings, &Settings::showExtensionsChanged, this, [this] {
        for (Entry &entry : m_base) {
            applyName(entry);
        }
        for (Entry &entry : m_deep) {
            applyName(entry);
        }
        rebuild();
    });
    connect(settings, &Settings::viewsChanged, this, [this] {
        Q_EMIT viewModeChanged();
        // Groups show only in Details.
        if (groupingWanted() != m_grouping) {
            rebuild();
        }
    });
    connect(Home::instance(), &Home::changed, this, [this] {
        if (isHome(m_url)) {
            rebuild();
        }
    });
    connect(FileOps::instance(), &FileOps::clipboardChanged, this, [this] {
        if (!m_rows.isEmpty()) {
            Q_EMIT dataChanged(index(0), index(int(m_rows.size()) - 1), {FadedRole});
        }
    });
    connect(Drives::instance(), &Drives::changed, this, [this] {
        if (isComputer(m_url)) {
            rebuild();
        }
    });
    connect(Drives::instance(), &Drives::mounted, this, [this](const QString &udi, const QString &path) {
        if (udi == m_pendingUdi) {
            m_pendingUdi.clear();
            openUrl(QUrl::fromLocalFile(path));
        }
    });

    // QML reads the selection through functions; this counter is what
    // tells its bindings to read again.
    connect(this, &FolderModel::selectionChanged, this, [this] {
        ++m_selectionRevision;
    });

    m_searchDelay.setSingleShot(true);
    m_searchDelay.setInterval(250);
    connect(&m_searchDelay, &QTimer::timeout, this, &FolderModel::startSearch);
    connect(SearchOptions::instance(), &SearchOptions::fileContentsChanged, this, [this] {
        if (!m_searchText.isEmpty()) {
            const QString text = std::exchange(m_searchText, QString());
            setSearchText(text);
        }
    });
}

FolderModel::~FolderModel()
{
    stopSearch();
    Home::instance()->detach(this);
}

int FolderModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_rows.size());
}

QHash<int, QByteArray> FolderModel::roleNames() const
{
    return {
        {NameRole, "name"},
        {FileNameRole, "fileName"},
        {IconRole, "iconName"},
        {UrlRole, "url"},
        {IsDirRole, "isDir"},
        {IsDriveRole, "isDrive"},
        {Col2Role, "col2"},
        {Col3Role, "col3"},
        {SizeRole, "sizeText"},
        {SelectedRole, "selected"},
        {PreviewRole, "preview"},
        {ModifiedRole, "modified"},
        {FadedRole, "faded"},
        {SubtitleRole, "subtitle"},
        {UsageRole, "usage"},
        {MimeRole, "mimeType"},
        {ChipRole, "chip"},
        {RemovableRole, "removable"},
        {GroupRole, "group"},
        {CollapsedRole, "collapsed"},
        {ExtraRole, "extra"},
    };
}

QVariant FolderModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_rows.size()) {
        return {};
    }
    const Entry &e = m_rows.at(index.row());
    switch (role) {
    case Qt::DisplayRole:
    case NameRole:
        return e.name;
    case FileNameRole:
        return e.fileName;
    case IconRole:
        return e.icon;
    case UrlRole:
        return e.url;
    case IsDirRole:
        return e.isDir;
    case IsDriveRole:
        return e.isDrive;
    case Col2Role:
        return e.col2;
    case Col3Role:
        return e.col3;
    case SizeRole:
        return e.sizeText;
    case SelectedRole:
        return e.selected;
    case PreviewRole:
        return e.preview;
    case ModifiedRole:
        return e.modified;
    case FadedRole:
        return e.hidden || FileOps::instance()->isCut(e.url);
    case SubtitleRole:
        return e.subtitle;
    case UsageRole:
        return e.usage;
    case MimeRole:
        return e.mime;
    case ChipRole:
        return e.chip;
    case RemovableRole:
        return e.removable;
    case GroupRole:
        return e.group;
    case CollapsedRole:
        return !e.group.isEmpty() && m_collapsed.contains(e.group);
    case ExtraRole: {
        QStringList texts;
        const QStringList columns = extraColumns();
        for (const QString &id : columns) {
            texts.append(extraText(e, id));
        }
        return texts;
    }
    }
    return {};
}

QString FolderModel::kind() const
{
    if (isComputer(m_url)) {
        return QStringLiteral("computer");
    }
    if (isHome(m_url)) {
        return QStringLiteral("home");
    }
    if (isGallery(m_url)) {
        return QStringLiteral("gallery");
    }
    if (isBin(m_url)) {
        return QStringLiteral("bin");
    }
    return QStringLiteral("folder");
}

QString FolderModel::title() const
{
    if (isComputer(m_url)) {
        return QCoreApplication::translate("FolderModel", "This computer");
    }
    if (isGallery(m_url)) {
        return QCoreApplication::translate("FolderModel", "Gallery");
    }
    if (isHome(m_url)) {
        return QCoreApplication::translate("FolderModel", "Home");
    }
    if (isBin(m_url)) {
        const QString path = m_url.path();
        if (path.isEmpty() || path == QStringLiteral("/")) {
            return QCoreApplication::translate("FolderModel", "Recycle Bin");
        }
        QString name = m_url.fileName();
        const auto dash = name.indexOf(QLatin1Char('-'));
        if (m_url.path().count(QLatin1Char('/')) == 1 && dash > 0) {
            name = name.mid(dash + 1);
        }
        return name;
    }
    if (m_url.isLocalFile()) {
        const QString path = m_url.toLocalFile();
        const QString clean = QDir::cleanPath(path);
        if (clean == homePath()) {
            return homeName();
        }
        const auto drives = Drives::instance()->list();
        for (const Drive &drive : drives) {
            if (drive.mounted && QDir::cleanPath(drive.mountPath) == clean) {
                return drive.name;
            }
        }
        return QFileInfo(clean).fileName();
    }
    const QString name = m_url.fileName();
    return name.isEmpty() ? m_url.host() : name;
}

QString FolderModel::iconName() const
{
    if (isComputer(m_url)) {
        return QStringLiteral("computer");
    }
    if (isHome(m_url)) {
        return QStringLiteral("user-home");
    }
    if (isGallery(m_url)) {
        return QStringLiteral("folder-pictures");
    }
    if (isBin(m_url) && (m_url.path().isEmpty() || m_url.path() == QStringLiteral("/"))) {
        return m_rows.isEmpty() ? QStringLiteral("user-trash") : QStringLiteral("user-trash-full");
    }
    if (m_url.isLocalFile()) {
        const QString clean = QDir::cleanPath(m_url.toLocalFile());
        const auto drives = Drives::instance()->list();
        for (const Drive &drive : drives) {
            if (drive.mounted && QDir::cleanPath(drive.mountPath) == clean) {
                return drive.themeIcon;
            }
        }
    }
    return QStringLiteral("folder");
}

QString FolderModel::editText() const
{
    if (isComputer(m_url)) {
        return QCoreApplication::translate("FolderModel", "This computer");
    }
    if (isGallery(m_url)) {
        return QCoreApplication::translate("FolderModel", "Gallery");
    }
    if (isHome(m_url)) {
        return QCoreApplication::translate("FolderModel", "Home");
    }
    if (isBin(m_url)) {
        return QCoreApplication::translate("FolderModel", "Recycle Bin");
    }
    if (m_url.isLocalFile()) {
        // A real path is typed and pasted here, so it stays a real path,
        // with the home folder written the short way.
        const QString path = QDir::cleanPath(m_url.toLocalFile());
        if (isUnder(path, homePath())) {
            return QStringLiteral("~") + path.mid(homePath().size());
        }
        // The system disk is "Loomra OS" everywhere, even here.
        return path == QStringLiteral("/") ? QStringLiteral("Loomra OS") : path;
    }
    return m_url.toDisplayString();
}

QVariantList FolderModel::crumbs() const
{
    QVariantList list;
    auto add = [&list](const QString &name, const QUrl &url) {
        list.append(QVariantMap{{QStringLiteral("name"), name}, {QStringLiteral("url"), url}});
    };
    if (isComputer(m_url)) {
        add(QCoreApplication::translate("FolderModel", "This computer"), computerUrl());
        return list;
    }
    if (isHome(m_url)) {
        add(QCoreApplication::translate("FolderModel", "Home"), homeUrl());
        return list;
    }
    if (isGallery(m_url)) {
        add(QCoreApplication::translate("FolderModel", "Gallery"), m_url);
        return list;
    }
    if (isBin(m_url)) {
        add(QCoreApplication::translate("FolderModel", "Recycle Bin"), binUrl());
        const QStringList parts = m_url.path().split(QLatin1Char('/'), Qt::SkipEmptyParts);
        QUrl url = binUrl();
        for (int i = 0; i < parts.size(); ++i) {
            QString name = parts.at(i);
            const auto dash = name.indexOf(QLatin1Char('-'));
            if (i == 0 && dash > 0) {
                name = name.mid(dash + 1);
            }
            url.setPath(url.path() + (url.path().endsWith(QLatin1Char('/')) ? QString() : QStringLiteral("/")) + parts.at(i));
            add(name, url);
        }
        return list;
    }
    if (m_url.isLocalFile()) {
        const QString path = QDir::cleanPath(m_url.toLocalFile());
        QString base;
        // A mapped network drive reads as a drive, as in File Explorer,
        // though its folder is in Home.
        const Drive network = Drives::instance()->driveFor(path);
        if (!network.folder.isEmpty()) {
            base = network.mountPath;
            add(QCoreApplication::translate("FolderModel", "This computer"), computerUrl());
            add(network.name, QUrl::fromLocalFile(base));
        } else if (isUnder(path, homePath())) {
            base = homePath();
            add(homeName(), QUrl::fromLocalFile(base));
        } else {
            const Drive drive = Drives::instance()->driveFor(path);
            base = drive.mountPath;
            add(QCoreApplication::translate("FolderModel", "This computer"), computerUrl());
            add(drive.name, QUrl::fromLocalFile(base));
        }
        const QStringList parts = path.mid(base.size()).split(QLatin1Char('/'), Qt::SkipEmptyParts);
        QString current = base == QStringLiteral("/") ? QString() : base;
        for (const QString &part : parts) {
            current += QLatin1Char('/') + part;
            add(part, QUrl::fromLocalFile(current));
        }
        return list;
    }
    QUrl url = m_url;
    url.setPath(QStringLiteral("/"));
    if (isAdmin(m_url)) {
        // The same trail as the folder itself; the root steps out of
        // administrator mode.
        add(QCoreApplication::translate("FolderModel", "This computer"), computerUrl());
        add(Drives::instance()->driveFor(QStringLiteral("/")).name, QUrl::fromLocalFile(QStringLiteral("/")));
    } else {
        add(m_url.host().isEmpty() ? m_url.scheme() : m_url.host(), url);
    }
    const QStringList parts = m_url.path().split(QLatin1Char('/'), Qt::SkipEmptyParts);
    QString current;
    for (const QString &part : parts) {
        current += QLatin1Char('/') + part;
        url.setPath(current);
        add(part, url);
    }
    return list;
}

bool FolderModel::writable() const
{
    if (m_url.isLocalFile()) {
        return QFileInfo(m_url.toLocalFile()).isWritable();
    }
    if (isBin(m_url) || isComputer(m_url) || isHome(m_url) || isGallery(m_url)) {
        return false;
    }
    const KFileItem root = m_lister->rootItem();
    return root.isNull() || root.isWritable();
}

QString FolderModel::scope() const
{
    if (isComputer(m_url) || isHome(m_url) || isGallery(m_url)) {
        return QString();
    }
    if (isBin(m_url)) {
        return QCoreApplication::translate("FolderModel", "Your Home folder only");
    }
    if (m_url.isLocalFile()) {
        const QString path = QDir::cleanPath(m_url.toLocalFile());
        const Drive drive = Drives::instance()->driveFor(path);
        if (!drive.folder.isEmpty()) {
            return drive.name;
        }
        if (isUnder(path, homePath())) {
            return QCoreApplication::translate("FolderModel", "Your Home folder only");
        }
        if (drive.removable) {
            return QCoreApplication::translate("FolderModel", "Removable drive");
        }
        if (!drive.system) {
            return drive.name;
        }
        return writable() ? QCoreApplication::translate("FolderModel", "Shared on this computer") : QCoreApplication::translate("FolderModel", "System files");
    }
    if (isAdmin(m_url)) {
        return QCoreApplication::translate("FolderModel", "Administrator");
    }
    return QCoreApplication::translate("FolderModel", "Network");
}

QString FolderModel::scopeDetail() const
{
    if (isComputer(m_url) || isHome(m_url) || isGallery(m_url)) {
        return QString();
    }
    if (isBin(m_url) || (m_url.isLocalFile() && isUnder(QDir::cleanPath(m_url.toLocalFile()), homePath()))) {
        const QFileInfo home(homePath());
        const bool others = home.permissions() & (QFileDevice::ReadOther | QFileDevice::ExeOther);
        return others ? QCoreApplication::translate("FolderModel", "You are in your Home folder. Other accounts on this computer can open it too, because its sharing settings allow that.")
                      : QCoreApplication::translate("FolderModel", "You are in your Home folder. Only your account can open the files here; other people who use this computer cannot.");
    }
    const QString s = scope();
    if (s == QCoreApplication::translate("FolderModel", "Removable drive")) {
        return QCoreApplication::translate("FolderModel", "This folder is on a drive you can unplug. Anyone who plugs it into another computer can open these files.");
    }
    if (s == QCoreApplication::translate("FolderModel", "System files")) {
        return QCoreApplication::translate("FolderModel", "These folders belong to Loomra OS. You can look around, but only an administrator can change them.");
    }
    if (s == QCoreApplication::translate("FolderModel", "Administrator")) {
        return QCoreApplication::translate("FolderModel", "You opened this folder as an administrator. Anything you change here changes Loomra OS itself, so take care.");
    }
    if (s == QCoreApplication::translate("FolderModel", "Network")) {
        return QCoreApplication::translate("FolderModel", "This folder is on another computer. Whoever runs that computer decides who can open it.");
    }
    return QCoreApplication::translate("FolderModel", "This folder is outside your Home folder, so other accounts on this computer may be able to open it.");
}

QStringList FolderModel::columnTitles() const
{
    if (isComputer(m_url)) {
        return {QCoreApplication::translate("FolderModel", "Name"), QCoreApplication::translate("FolderModel", "Type"), QCoreApplication::translate("FolderModel", "Free space"), QCoreApplication::translate("FolderModel", "Total size")};
    }
    if (isBin(m_url)) {
        return {QCoreApplication::translate("FolderModel", "Name"), QCoreApplication::translate("FolderModel", "Date deleted"), QCoreApplication::translate("FolderModel", "Original location"), QCoreApplication::translate("FolderModel", "Size")};
    }
    if (isHome(m_url)) {
        // Favourites show when they were changed, Recent when they were
        // opened.
        return {QCoreApplication::translate("FolderModel", "Name"), QCoreApplication::translate("FolderModel", "Date"), QCoreApplication::translate("FolderModel", "File location"), QCoreApplication::translate("FolderModel", "Size")};
    }
    if (isGallery(m_url)) {
        return {QCoreApplication::translate("FolderModel", "Name"), QCoreApplication::translate("FolderModel", "Date taken"), QCoreApplication::translate("FolderModel", "Type"), QCoreApplication::translate("FolderModel", "Size")};
    }
    QStringList titles;
    if (!m_searchText.isEmpty()) {
        titles = {QCoreApplication::translate("FolderModel", "Name"), QCoreApplication::translate("FolderModel", "Date modified"), QCoreApplication::translate("FolderModel", "Folder"), QCoreApplication::translate("FolderModel", "Size")};
    } else {
        titles = {QCoreApplication::translate("FolderModel", "Name"), QCoreApplication::translate("FolderModel", "Date modified"), QCoreApplication::translate("FolderModel", "Type"), QCoreApplication::translate("FolderModel", "Size")};
    }
    const QStringList extra = extraColumns();
    for (const QString &id : extra) {
        titles.append(extraTitle(id));
    }
    return titles;
}

QStringList FolderModel::extraColumns() const
{
    return isComputer(m_url) || isBin(m_url) || isHome(m_url) || isGallery(m_url) ? QStringList() : m_extra;
}

QVariantList FolderModel::columnChoices() const
{
    QVariantList list;
    const QStringList titles = columnTitles();
    for (int i = 0; i < 4 && i < titles.size(); ++i) {
        list.append(QVariantMap{{QStringLiteral("id"), QString()}, {QStringLiteral("title"), titles.at(i)}, {QStringLiteral("checked"), true}, {QStringLiteral("fixed"), true}});
    }
    if (isComputer(m_url) || isBin(m_url) || isHome(m_url) || isGallery(m_url)) {
        return list;
    }
    for (const char *raw : extraIds) {
        const QString id = QString::fromLatin1(raw);
        list.append(QVariantMap{{QStringLiteral("id"), id}, {QStringLiteral("title"), extraTitle(id)}, {QStringLiteral("checked"), m_extra.contains(id)}, {QStringLiteral("fixed"), false}});
    }
    return list;
}

qreal FolderModel::widestText(int column, const QFont &font) const
{
    const QFontMetricsF metrics(font);
    const QString extraId = column >= 4 ? extraColumns().value(column - 4) : QString();
    if (column >= 4 && extraId.isEmpty()) {
        return 0;
    }
    if (extraId == QLatin1String("rating")) {
        return 5 * 16;
    }
    qreal widest = 0;
    for (const Entry &e : m_rows) {
        const QString text = column == 0 ? e.name : column == 1 ? e.col2 : column == 2 ? e.col3 : column == 3 ? e.sizeText : extraText(e, extraId);
        widest = std::max(widest, metrics.horizontalAdvance(text));
    }
    return std::ceil(widest);
}

void FolderModel::toggleColumn(const QString &id)
{
    if (extraTitle(id).isEmpty() || isComputer(m_url) || isBin(m_url) || isHome(m_url) || isGallery(m_url)) {
        return;
    }
    const int at = int(m_extra.indexOf(id));
    if (at >= 0) {
        m_extra.removeAt(at);
        // Sorted by the column taken away: back to the name. One after it
        // moves along with its column.
        if (m_sortColumn == 4 + at) {
            m_sortColumn = 0;
            m_descending = false;
            Settings::instance()->setSortFor(m_url, m_sortColumn, m_descending);
            Q_EMIT sortChanged();
        } else if (m_sortColumn > 4 + at) {
            m_sortColumn -= 1;
            Settings::instance()->setSortFor(m_url, m_sortColumn, m_descending);
            Q_EMIT sortChanged();
        }
    } else {
        // Kept in the order the menu offers them.
        m_extra.append(id);
        QStringList ordered;
        for (const char *raw : extraIds) {
            if (m_extra.contains(QString::fromLatin1(raw))) {
                ordered.append(QString::fromLatin1(raw));
            }
        }
        const QString sortedId = m_sortColumn >= 4 ? m_extra.value(m_sortColumn - 4) : QString();
        m_extra = ordered;
        if (!sortedId.isEmpty()) {
            m_sortColumn = 4 + int(m_extra.indexOf(sortedId));
            Settings::instance()->setSortFor(m_url, m_sortColumn, m_descending);
            Q_EMIT sortChanged();
        }
    }
    Settings::instance()->setColumnsFor(m_url, m_extra);
    Q_EMIT columnsChanged();
    if (!m_rows.isEmpty()) {
        Q_EMIT dataChanged(index(0), index(int(m_rows.size()) - 1), {ExtraRole});
    }
    loadDetails();
    loadUserMeta();
}

QString FolderModel::extraText(const Entry &e, const QString &id) const
{
    if (id == QLatin1String("created")) {
        return e.created > 0 ? Format::date(QDateTime::fromSecsSinceEpoch(e.created)) : QString();
    }
    if (id == QLatin1String("dimensions")) {
        return e.dimensions;
    }
    if (id == QLatin1String("length")) {
        return e.seconds >= 0 ? duration(e.seconds) : QString();
    }
    if (id == QLatin1String("authors")) {
        return e.authors;
    }
    if (id == QLatin1String("tags")) {
        return e.tags.join(QStringLiteral("; "));
    }
    // The view draws stars; the text is the count, for reading aloud.
    if (id == QLatin1String("rating")) {
        return e.stars > 0 ? QString::number(e.stars) : QString();
    }
    return QString();
}

int FolderModel::compareExtra(const Entry &a, const Entry &b, const QString &id) const
{
    auto order = [](qint64 x, qint64 y) {
        return x < y ? -1 : x > y ? 1 : 0;
    };
    if (id == QLatin1String("created")) {
        return order(a.created, b.created);
    }
    if (id == QLatin1String("dimensions")) {
        return order(a.pixels, b.pixels);
    }
    if (id == QLatin1String("length")) {
        return order(a.seconds, b.seconds);
    }
    if (id == QLatin1String("authors")) {
        return m_collator.compare(a.authors, b.authors);
    }
    if (id == QLatin1String("tags")) {
        // Untagged items go after tagged ones, as on Windows.
        if (a.tags.isEmpty() != b.tags.isEmpty()) {
            return a.tags.isEmpty() ? 1 : -1;
        }
        return m_collator.compare(a.tags.join(QLatin1Char(';')), b.tags.join(QLatin1Char(';')));
    }
    if (id == QLatin1String("rating")) {
        return order(a.stars, b.stars);
    }
    return 0;
}

// Dimensions, length and authors mean opening each file, so they are read
// on a worker thread once the folder is listed, and fill in as they come.
void FolderModel::loadDetails()
{
    const int generation = ++m_detailsGeneration;
    const QStringList columns = extraColumns();
    const bool dimensions = columns.contains(QLatin1String("dimensions"));
    const bool length = columns.contains(QLatin1String("length"));
    const bool authors = columns.contains(QLatin1String("authors"));
    if (!dimensions && !length && !authors) {
        return;
    }
    QList<QPair<QUrl, QString>> files;
    for (const Entry &e : std::as_const(m_base)) {
        // A cloud file that is online only would be downloaded to read it.
        if (e.isDir || !e.url.isLocalFile() || CloudDrives::instance()->onlineOnly(e.url.toLocalFile())) {
            continue;
        }
        const bool picture = e.mime.startsWith(QLatin1String("image/"));
        const bool media = e.mime.startsWith(QLatin1String("video/")) || e.mime.startsWith(QLatin1String("audio/"));
        if ((dimensions && (picture || e.mime.startsWith(QLatin1String("video/")))) || (length && media)
            || (authors && (isDocument(e.mime) || e.mime.startsWith(QLatin1String("audio/"))))) {
            files.append({e.url, e.mime});
        }
        // A folder of thousands of photos fills in the first few thousand.
        if (files.size() >= 3000) {
            break;
        }
    }
    if (files.isEmpty()) {
        return;
    }
    struct Found {
        QString dimensions;
        qint64 pixels = -1;
        qint64 seconds = -1;
        QString authors;
    };
    QPointer<FolderModel> self(this);
    (void)QtConcurrent::run([self, generation, files, dimensions, length, authors] {
        KFileMetaData::ExtractorCollection collection;
        QHash<QUrl, Found> found;
        for (const auto &[url, mime] : files) {
            if (!self || self->m_detailsGeneration != generation) {
                return;
            }
            const QString path = url.toLocalFile();
            Found f;
            if (dimensions && mime.startsWith(QLatin1String("image/"))) {
                // Only the header is read.
                const QSize size = QImageReader(path).size();
                if (size.isValid()) {
                    f.dimensions = QStringLiteral("%1 x %2").arg(size.width()).arg(size.height());
                    f.pixels = qint64(size.width()) * size.height();
                }
            }
            const bool needsExtractor = (dimensions && mime.startsWith(QLatin1String("video/"))) || (length && (mime.startsWith(QLatin1String("video/")) || mime.startsWith(QLatin1String("audio/"))))
                || (authors && !mime.startsWith(QLatin1String("image/")));
            if (needsExtractor) {
                KFileMetaData::SimpleExtractionResult result(path, mime, KFileMetaData::ExtractionResult::ExtractMetaData);
                const auto extractors = collection.fetchExtractors(mime);
                for (KFileMetaData::Extractor *extractor : extractors) {
                    extractor->extract(&result);
                }
                const auto properties = result.properties();
                const int width = properties.value(KFileMetaData::Property::Width).toInt();
                const int height = properties.value(KFileMetaData::Property::Height).toInt();
                if (dimensions && width > 0 && height > 0 && f.pixels < 0) {
                    f.dimensions = QStringLiteral("%1 x %2").arg(width).arg(height);
                    f.pixels = qint64(width) * height;
                }
                if (length && properties.contains(KFileMetaData::Property::Duration)) {
                    f.seconds = qint64(properties.value(KFileMetaData::Property::Duration).toDouble());
                }
                if (authors) {
                    QStringList names;
                    for (const auto property : {KFileMetaData::Property::Author, KFileMetaData::Property::Artist}) {
                        const auto values = properties.values(property);
                        for (const QVariant &value : values) {
                            const QString name = value.toString().trimmed();
                            if (!name.isEmpty() && !names.contains(name)) {
                                names.append(name);
                            }
                        }
                        if (!names.isEmpty()) {
                            break;
                        }
                    }
                    f.authors = names.join(QStringLiteral("; "));
                }
            }
            found.insert(url, f);
        }
        QMetaObject::invokeMethod(qApp, [self, generation, found] {
            if (!self || self->m_detailsGeneration != generation) {
                return;
            }
            auto apply = [&found](QList<Entry> &entries) {
                for (Entry &e : entries) {
                    const auto it = found.constFind(e.url);
                    if (it != found.cend()) {
                        e.dimensions = it->dimensions;
                        e.pixels = it->pixels;
                        e.seconds = it->seconds;
                        e.authors = it->authors;
                    }
                }
            };
            apply(self->m_base);
            if (self->m_sortColumn >= 4) {
                self->rebuild();
                return;
            }
            apply(self->m_rows);
            if (!self->m_rows.isEmpty()) {
                Q_EMIT self->dataChanged(self->index(0), self->index(int(self->m_rows.size()) - 1), {ExtraRole});
            }
        });
    });
}

bool FolderModel::userMetaWanted() const
{
    if (isComputer(m_url) || isBin(m_url) || isHome(m_url) || !m_url.isLocalFile()) {
        return false;
    }
    const QStringList columns = extraColumns();
    return columns.contains(QLatin1String("tags")) || columns.contains(QLatin1String("rating")) || m_groupBy == 5 || m_groupBy == 6 || !m_searchText.isEmpty();
}

void FolderModel::readUserMeta(Entry &e) const
{
    if (!e.url.isLocalFile()) {
        return;
    }
    const UserMeta::Brief brief = UserMeta::brief(e.url.toLocalFile());
    e.tags = brief.tags;
    e.stars = brief.stars;
}

// Tags and ratings live in each item's attributes, so they are read on a
// worker thread after the listing, only while something needs them.
void FolderModel::loadUserMeta()
{
    const int generation = ++m_userMetaGeneration;
    if (!userMetaWanted()) {
        return;
    }
    QList<QUrl> urls;
    for (const Entry &e : std::as_const(m_base)) {
        if (e.stars < 0 && e.url.isLocalFile()) {
            urls.append(e.url);
        }
    }
    if (urls.isEmpty()) {
        return;
    }
    QPointer<FolderModel> self(this);
    (void)QtConcurrent::run([self, generation, urls] {
        QHash<QUrl, UserMeta::Brief> found;
        for (const QUrl &url : urls) {
            if (!self || self->m_userMetaGeneration != generation) {
                return;
            }
            found.insert(url, UserMeta::brief(url.toLocalFile()));
        }
        QMetaObject::invokeMethod(qApp, [self, generation, found] {
            if (!self || self->m_userMetaGeneration != generation) {
                return;
            }
            for (Entry &e : self->m_base) {
                const auto it = found.constFind(e.url);
                if (it != found.cend()) {
                    e.tags = it->tags;
                    e.stars = it->stars;
                }
            }
            self->rebuild();
        });
    });
}

void FolderModel::onUserMetaWritten(const QList<QUrl> &urls)
{
    if (!userMetaWanted()) {
        return;
    }
    bool touched = false;
    for (Entry &e : m_base) {
        if (urls.contains(e.url)) {
            readUserMeta(e);
            touched = true;
        }
    }
    for (Entry &e : m_deep) {
        if (urls.contains(e.url)) {
            readUserMeta(e);
            touched = true;
        }
    }
    if (touched) {
        rebuild();
    }
}

bool FolderModel::canGoUp() const
{
    if (isComputer(m_url) || isHome(m_url) || isGallery(m_url)) {
        return false;
    }
    if (isBin(m_url)) {
        return !(m_url.path().isEmpty() || m_url.path() == QStringLiteral("/"));
    }
    if (m_url.isLocalFile()) {
        // From the top of a drive, up goes to This computer, as on Windows.
        return true;
    }
    return m_url.path().size() > 1;
}

QVariantList FolderModel::recent() const
{
    QVariantList list;
    QList<QUrl> seen{m_url};
    for (auto it = m_back.crbegin(); it != m_back.crend() && list.size() < 10; ++it) {
        if (seen.contains(*it)) {
            continue;
        }
        seen.append(*it);
        list.append(QVariantMap{{QStringLiteral("url"), *it},
                                {QStringLiteral("name"), it->isLocalFile() ? friendlyPath(QDir::cleanPath(it->toLocalFile()))
                                                         : isComputer(*it) ? QCoreApplication::translate("FolderModel", "This computer")
                                                         : isHome(*it) ? QCoreApplication::translate("FolderModel", "Home")
                                                         : isGallery(*it) ? QCoreApplication::translate("FolderModel", "Gallery")
                                                         : isBin(*it) ? QCoreApplication::translate("FolderModel", "Recycle Bin")
                                                                      : it->toDisplayString()}});
    }
    return list;
}

QString FolderModel::viewMode() const
{
    // Home lists its files in rows under Quick access, as Windows does.
    if (isHome(m_url)) {
        return QStringLiteral("details");
    }
    if (isGallery(m_url)) {
        return Gallery::instance()->viewMode();
    }
    return Settings::instance()->viewFor(m_url);
}

void FolderModel::setViewMode(const QString &mode)
{
    if (isGallery(m_url)) {
        Gallery::instance()->setViewMode(mode);
        return;
    }
    if (!isHome(m_url) && mode != viewMode()) {
        Settings::instance()->setViewFor(m_url, mode);
    }
}

void FolderModel::openUrl(const QUrl &address)
{
    // "Show in folder" for a folder (ShowItems, --select) marks the address
    // so the folder is shown selected in its parent rather than opened.
    QUrl url = address;
    const bool select = url.fragment() == QLatin1String("wildos-select");
    if (select) {
        url.setFragment(QString());
    }
    if (url.isLocalFile()) {
        const QFileInfo info(url.toLocalFile());
        // Asked to open a file, Files opens its folder with it selected,
        // the way "Show in folder" works everywhere else.
        if (info.exists() && (!info.isDir() || (select && info.absoluteFilePath() != QStringLiteral("/")))) {
            m_pending = {QUrl::fromLocalFile(info.absoluteFilePath())};
            navigate(QUrl::fromLocalFile(info.absolutePath()), true);
            return;
        }
    }
    navigate(url, true);
}

void FolderModel::openAsAdmin()
{
    if (!m_denied || !m_url.isLocalFile()) {
        return;
    }
    QUrl url;
    url.setScheme(QStringLiteral("admin"));
    url.setPath(QDir::cleanPath(m_url.toLocalFile()));
    // Back skips the "no permission" page, as it does on Windows.
    navigate(url, false);
}

bool FolderModel::openText(const QString &input)
{
    QString text = input.trimmed();
    if (text.isEmpty()) {
        return false;
    }
    const QString lower = text.toLower();
    // The names this window shows, in the language it shows them in, are
    // typed back too.
    if (lower == QStringLiteral("this computer") || lower == QStringLiteral("computer") || lower == tr("This computer").toLower()) {
        openUrl(computerUrl());
        return true;
    }
    if (lower == QStringLiteral("bin") || lower == QStringLiteral("recycle bin") || lower == tr("Recycle Bin").toLower()) {
        openUrl(binUrl());
        return true;
    }
    if (lower == QStringLiteral("wild os") || lower == QStringLiteral("local disk")) {
        openUrl(QUrl::fromLocalFile(QStringLiteral("/")));
        return true;
    }
    if (lower == QStringLiteral("home") || lower == tr("Home").toLower()) {
        openUrl(homeUrl());
        return true;
    }
    if (lower == QStringLiteral("gallery") || lower == tr("Gallery").toLower()) {
        openUrl(Gallery::pageUrl());
        return true;
    }
    if (text.startsWith(QLatin1Char('~'))) {
        text = homePath() + text.mid(1);
    }
    // A Windows network path, \\nas\share\folder, is the same place as
    // smb://nas/share/folder.
    if (text.startsWith(QStringLiteral("\\\\")) && text.size() > 2) {
        QUrl smb;
        smb.setScheme(QStringLiteral("smb"));
        const QString rest = text.mid(2).replace(QLatin1Char('\\'), QLatin1Char('/'));
        const int slash = rest.indexOf(QLatin1Char('/'));
        smb.setHost(slash < 0 ? rest : rest.left(slash));
        if (slash >= 0) {
            smb.setPath(rest.mid(slash));
        }
        if (!smb.isValid() || smb.host().isEmpty()) {
            return false;
        }
        openUrl(smb);
        return true;
    }
    QUrl url;
    if (QDir::isAbsolutePath(text)) {
        url = QUrl::fromLocalFile(QDir::cleanPath(text));
    } else if (text.contains(QStringLiteral(":/"))) {
        url = QUrl::fromUserInput(text);
    } else if (m_url.isLocalFile()) {
        url = QUrl::fromLocalFile(QDir::cleanPath(QDir(m_url.toLocalFile()).filePath(text)));
    } else {
        return false;
    }
    if (url.isLocalFile()) {
        const QFileInfo info(url.toLocalFile());
        if (!info.exists()) {
            return false;
        }
        if (!info.isDir()) {
            FileOps::instance()->open({url});
            return true;
        }
    }
    openUrl(url);
    return true;
}

void FolderModel::navigate(const QUrl &target, bool record)
{
    QUrl url = target.adjusted(QUrl::StripTrailingSlash | QUrl::NormalizePathSegments);
    if (url.isEmpty()) {
        return;
    }
    if (isBin(target)) {
        url = target;
        if (url.path().isEmpty()) {
            url.setPath(QStringLiteral("/"));
        }
    }
    if (url.isLocalFile() && url.toLocalFile().isEmpty()) {
        url = QUrl::fromLocalFile(QStringLiteral("/"));
    }
    // A share that is mapped opens as its folder, however it was reached
    // (a pin, Network, the address bar), never through KIO again.
    QString driveUdi;
    const QString mapped = Drives::instance()->mappedFolder(url, &driveUdi);
    if (!mapped.isEmpty()) {
        url = QUrl::fromLocalFile(mapped);
    } else if (!driveUdi.isEmpty()) {
        openDrive(driveUdi);
        return;
    }
    if (url == m_url && m_listed) {
        refresh();
        return;
    }
    if (record && !m_url.isEmpty()) {
        m_back.append(m_url);
        m_forward.clear();
    }

    stopSearch();
    m_searchText.clear();
    m_query = SearchQuery();
    m_searchHits.clear();
    m_searchLimited = false;
    m_deep.clear();
    m_base.clear();
    m_url = url;
    m_current = -1;
    m_anchor = -1;
    m_listed = true;
    const int sortedBy = m_sortColumn;
    const bool wasDescending = m_descending;
    Settings::instance()->sortFor(m_url, &m_sortColumn, &m_descending);
    m_extra = Settings::instance()->columnsFor(m_url);
    m_extra.removeIf([](const QString &id) {
        return extraTitle(id).isEmpty();
    });
    if (m_sortColumn >= 4 + extraColumns().size()) {
        m_sortColumn = 0;
        m_descending = false;
    }
    Settings::instance()->groupFor(m_url, &m_groupBy, &m_groupDescending);
    m_collapsed.clear();
    ++m_detailsGeneration;
    setError(QString());
    rebuild();
    Q_EMIT groupChanged();

    if (m_sortColumn != sortedBy || m_descending != wasDescending) {
        Q_EMIT sortChanged();
    }
    Q_EMIT searchTextChanged();
    Q_EMIT urlChanged();
    Q_EMIT columnsChanged();
    Q_EMIT historyChanged();
    Q_EMIT viewModeChanged();

    if (!isGallery(url)) {
        delete m_gallery;
    }
    if (isHome(url)) {
        m_lister->stop();
        setLoading(false);
        Home::instance()->attach(this);
        rebuild();
        return;
    }
    Home::instance()->detach(this);
    if (isGallery(url)) {
        m_lister->stop();
        startGallery();
        return;
    }
    if (isComputer(url)) {
        Drives::instance()->refresh();
        m_lister->stop();
        setLoading(false);
        rebuild();
        return;
    }
    Home::instance()->recordVisit(url);
    m_lister->openUrl(url, KCoreDirLister::NoFlags);
}

void FolderModel::back()
{
    if (m_back.isEmpty()) {
        return;
    }
    m_forward.prepend(m_url);
    const QUrl previous = m_back.takeLast();
    const QUrl from = m_url;
    navigate(previous, false);
    // Coming back out of a folder leaves it selected, so the way back in
    // is under the cursor.
    m_pending = {from};
}

void FolderModel::forward()
{
    if (m_forward.isEmpty()) {
        return;
    }
    m_back.append(m_url);
    navigate(m_forward.takeFirst(), false);
    Q_EMIT historyChanged();
}

void FolderModel::up()
{
    if (!canGoUp()) {
        return;
    }
    const QUrl from = m_url;
    if (m_url.isLocalFile()) {
        const QString path = QDir::cleanPath(m_url.toLocalFile());
        const auto drives = Drives::instance()->list();
        for (const Drive &drive : drives) {
            if (drive.mounted && QDir::cleanPath(drive.mountPath) == path) {
                openUrl(computerUrl());
                return;
            }
        }
    }
    openUrl(KIO::upUrl(m_url));
    m_pending = {from};
}

void FolderModel::refresh()
{
    if (isHome(m_url)) {
        Home::instance()->refresh();
        return;
    }
    if (isComputer(m_url)) {
        Drives::instance()->refresh();
        rebuild();
        return;
    }
    if (isGallery(m_url)) {
        startGallery();
        return;
    }
    m_lister->updateDirectory(m_url);
    if (!m_searchText.isEmpty()) {
        startSearch();
    }
}

void FolderModel::goToRecent(int index)
{
    const QVariantList list = recent();
    if (index >= 0 && index < list.size()) {
        openUrl(list.at(index).toMap().value(QStringLiteral("url")).toUrl());
    }
}

void FolderModel::activate(int row)
{
    if (row < 0 || row >= m_rows.size()) {
        return;
    }
    const Entry &e = m_rows.at(row);
    if (e.isDrive) {
        if (e.url.isValid() && !e.url.isEmpty()) {
            openUrl(e.url);
        } else {
            openDrive(e.udi);
        }
        return;
    }
    if (e.isDir) {
        openUrl(e.url);
        return;
    }
    if (isBin(m_url)) {
        Q_EMIT failed(QCoreApplication::translate("FolderModel", "Files in the Recycle Bin cannot be opened. Restore it first, then open it from where it was."));
        return;
    }
    // A shortcut to a folder opens that folder right here, as a .lnk to a
    // folder does in File Explorer.
    if (e.url.isLocalFile() && e.url.path().endsWith(QLatin1String(".desktop"))) {
        const KDesktopFile desktop(e.url.toLocalFile());
        if (desktop.hasLinkType()) {
            const QUrl target(desktop.readUrl());
            if (target.isLocalFile() && QFileInfo(target.toLocalFile()).isDir()) {
                openUrl(target);
                return;
            }
        }
    }
    // A disc image opens as a drive, right here, as File Explorer mounts one.
    if (e.url.isLocalFile() && Drives::isDiscImage(e.url.toLocalFile())) {
        m_pendingUdi = Drives::imageUdi(e.url.toLocalFile());
        Drives::instance()->mountImage(e.url.toLocalFile());
        return;
    }
    FileOps::instance()->open({e.url});
}

bool FolderModel::isDiscImageAt(int row) const
{
    if (row < 0 || row >= m_rows.size()) {
        return false;
    }
    const Entry &e = m_rows.at(row);
    return !e.isDir && !e.isDrive && e.url.isLocalFile() && Drives::isDiscImage(e.url.toLocalFile());
}

void FolderModel::openDrive(const QString &udi)
{
    m_pendingUdi = udi;
    Drives::instance()->mount(udi);
}

// Files that belong to the system, not to the person: Windows' recycle bin
// and folder settings in the folders shared with Windows mode, the thumbnail
// cache, and KDE's own folder files. Like Windows' protected system files,
// they stay out of sight even with hidden items shown.
static bool isSystemItem(const QString &name)
{
    static const QStringList names = {QStringLiteral("$RECYCLE.BIN"), QStringLiteral("desktop.ini"),
                                      QStringLiteral("Thumbs.db"), QStringLiteral(".directory"), QStringLiteral(".hidden")};
    return names.contains(name, Qt::CaseInsensitive);
}

FolderModel::Entry FolderModel::makeEntry(const KFileItem &item, const QString &relativeDir) const
{
    Entry e;
    e.item = item;
    e.url = item.url();
    e.isDir = item.isDir();
    e.hidden = item.isHidden();
    e.fileName = relativeDir.isNull() ? item.text() : item.url().fileName();
    const QMimeType mime = item.determineMimeType();
    e.mime = mime.name();
    QString icon = item.iconName();
    if (icon.isEmpty()) {
        icon = e.isDir ? QStringLiteral("folder") : mime.iconName();
    }
    e.icon = icon + QLatin1Char(',') + (e.isDir ? QStringLiteral("folder") : mime.genericIconName());
    const QDateTime modified = item.time(KFileItem::ModificationTime);
    e.modified = modified.isValid() ? modified.toSecsSinceEpoch() : 0;
    const QDateTime created = item.time(KFileItem::CreationTime);
    e.created = created.isValid() ? created.toSecsSinceEpoch() : 0;
    e.typeName = Format::typeName(mime, e.isDir);
    e.sizeKey = e.isDir ? -1 : qint64(item.size());
    e.sizeText = e.isDir ? QString() : Format::size(e.sizeKey);
    // Programs (a Windows .exe, an AppImage) show their own icon whatever
    // their size: only the icon is read, not the whole installer.
    const bool program = mime.inherits(QStringLiteral("application/x-msdownload")) || mime.inherits(QStringLiteral("application/vnd.appimage"))
        || mime.inherits(QStringLiteral("application/x-iso9660-appimage"));
    e.preview = !e.isDir && item.isLocalFile() && previewable(mime) && (program || e.sizeKey < 100LL * 1024 * 1024);
    // Making a preview of an online-only cloud file would download all of
    // it; its icon stands in until it is on this PC.
    if (e.preview && CloudDrives::instance()->onlineOnly(item.localPath())) {
        e.preview = false;
    }
    // A folder given a picture (Properties > Customise) shows it on its
    // large icon, drawn by the thumbnail provider.
    if (e.isDir && item.isLocalFile()) {
        e.preview = !FolderLook::pictureFor(item.localPath()).isEmpty();
    }

    if (isBin(m_url)) {
        const KIO::UDSEntry uds = item.entry();
        const QString original = uds.stringValue(KIO::UDSEntry::UDS_EXTRA);
        const QDateTime deleted = QDateTime::fromString(uds.stringValue(KIO::UDSEntry::UDS_EXTRA + 1), Qt::ISODate);
        e.col2 = Format::date(deleted);
        e.col2Key = deleted.isValid() ? deleted.toSecsSinceEpoch() : 0;
        e.col3 = original.isEmpty() ? QString() : friendlyPath(QFileInfo(original).absolutePath());
    } else {
        e.col2 = Format::date(modified);
        e.col2Key = e.modified;
        if (!relativeDir.isNull()) {
            e.col3 = relativeDir.isEmpty() ? title() : title() + QLatin1Char('/') + relativeDir;
        } else {
            e.col3 = e.typeName;
        }
    }
    applyName(e);
    return e;
}

void FolderModel::applyName(Entry &e) const
{
    if (e.isDrive) {
        return;
    }
    // Shortcuts show the name of what they open, as they do on Windows.
    if (e.mime == QStringLiteral("application/x-desktop") && e.url.isLocalFile()) {
        const QString name = KDesktopFile(e.url.toLocalFile()).readName();
        if (!name.isEmpty()) {
            e.name = name;
            return;
        }
    }
    e.name = Format::visibleName(e.fileName, e.isDir, Settings::instance()->showExtensions());
}

QList<FolderModel::Entry> FolderModel::driveEntries() const
{
    QList<Entry> list;
    const auto drives = Drives::instance()->list();
    for (const Drive &drive : drives) {
        Entry e;
        e.isDir = true;
        e.isDrive = true;
        e.udi = drive.udi;
        e.name = drive.name;
        e.fileName = drive.name;
        e.icon = drive.themeIcon + QStringLiteral(",drive-harddisk");
        const bool cloud = drive.kind == QLatin1String("cloud");
        const bool phone = drive.kind == QLatin1String("phone");
        const bool network = !phone && drive.url.isValid() && !drive.url.isEmpty();
        e.url = drive.target();
        e.col2 = cloud ? QCoreApplication::translate("FolderModel", "Cloud drive")
            : phone ? QCoreApplication::translate("FolderModel", "Portable device")
            : network ? QCoreApplication::translate("FolderModel", "Network drive")
            : drive.system ? QCoreApplication::translate("FolderModel", "Local disk")
            : drive.removable ? QCoreApplication::translate("FolderModel", "Removable drive")
            : QCoreApplication::translate("FolderModel", "Drive");
        e.chip = drive.chip;
        e.removable = drive.removable;
        e.col3 = drive.free >= 0 ? Format::size(drive.free) : QString();
        e.col2Key = 0;
        e.sizeKey = drive.total;
        e.sizeText = drive.total > 0 ? Format::size(drive.total) : QString();
        if (cloud) {
            e.subtitle = drive.mounted ? QCoreApplication::translate("FolderModel", "Files stay online until you open them")
                                       : QCoreApplication::translate("FolderModel", "Disconnected, open it to connect");
        } else if (phone) {
            e.subtitle = QCoreApplication::translate("FolderModel", "Connected by USB");
        } else if (network) {
            // Where it is, written the way Windows writes a share.
            e.subtitle = drive.url.scheme() == QLatin1String("smb")
                ? QStringLiteral("\\\\") + drive.url.host() + drive.url.path().replace(QLatin1Char('/'), QLatin1Char('\\'))
                : drive.url.toDisplayString();
        } else if (drive.blank) {
            e.subtitle = QCoreApplication::translate("FolderModel", "%1, needs formatting before it can be used").arg(Format::size(drive.total));
        } else if (drive.free >= 0 && drive.total > 0) {
            e.subtitle = drive.removable
                ? QCoreApplication::translate("FolderModel", "%1 free of %2, remove safely before unplugging").arg(Format::size(drive.free), Format::size(drive.total))
                : QCoreApplication::translate("FolderModel", "%1 free of %2").arg(Format::size(drive.free), Format::size(drive.total));
            e.usage = 1.0 - double(drive.free) / double(drive.total);
        } else {
            e.subtitle = QCoreApplication::translate("FolderModel", "Not opened yet");
        }
        list.append(e);
    }
    return list;
}

bool FolderModel::lessThan(const Entry &a, const Entry &b) const
{
    if (a.isDrive != b.isDrive) {
        return a.isDrive;
    }
    if (a.isDrive) {
        // The system disk leads, then drives in the order they appeared.
        return false;
    }
    if (m_grouping) {
        // Grouped by size, folders have no size and come first.
        if (m_groupBy == 4 && a.isDir != b.isDir) {
            return a.isDir;
        }
        int g = m_groupBy == 3 ? m_collator.compare(a.group, b.group) : a.groupRank < b.groupRank ? -1 : a.groupRank > b.groupRank ? 1 : 0;
        if (m_groupBy == 6 && g == 0) {
            g = m_collator.compare(a.group, b.group);
        } else if (m_groupBy == 6) {
            // Unspecified stays last whichever way the groups run.
            return a.groupRank < b.groupRank;
        }
        if (g != 0) {
            return m_groupDescending ? g > 0 : g < 0;
        }
    }
    if (a.isDir != b.isDir) {
        return a.isDir;
    }
    int c = 0;
    switch (m_sortColumn) {
    case 1:
        c = a.col2Key < b.col2Key ? -1 : a.col2Key > b.col2Key ? 1 : 0;
        break;
    case 2:
        c = m_collator.compare(a.col3, b.col3);
        break;
    case 3:
        c = a.sizeKey < b.sizeKey ? -1 : a.sizeKey > b.sizeKey ? 1 : 0;
        break;
    case 0:
        break;
    default:
        c = compareExtra(a, b, m_extra.value(m_sortColumn - 4));
        break;
    }
    if (c == 0) {
        c = m_collator.compare(a.name, b.name);
        if (m_sortColumn != 0) {
            return c < 0;
        }
    }
    return m_descending ? c > 0 : c < 0;
}

bool FolderModel::matchesSearch(const Entry &e) const
{
    if (m_searchText.isEmpty()) {
        return true;
    }
    if (m_searchHits.contains(e.url)) {
        return true;
    }
    SearchItem item = searchItemFor(e.item);
    item.displayName = e.name;
    SearchQuery::Reader reader;
    if (!m_searchReadsContents) {
        reader.contains = [](const QString &) {
            return false;
        };
    }
    if (!e.tags.isEmpty()) {
        reader.tags = [&e] {
            return e.tags;
        };
    }
    // File Explorer also finds an item by a word in its tags.
    return m_query.match(item, &reader) == SearchMatch::Yes || std::any_of(e.tags.cbegin(), e.tags.cend(), [this](const QString &tag) {
               return tag.contains(m_searchText, Qt::CaseInsensitive);
           });
}

bool FolderModel::searching() const
{
    return m_searchJob != nullptr;
}

int FolderModel::searchLimit() const
{
    return SearchJob::walkLimit;
}

void FolderModel::rebuild()
{
    QSet<QUrl> selected;
    for (const Entry &e : std::as_const(m_rows)) {
        if (e.selected) {
            selected.insert(e.url);
        }
    }
    const QUrl currentUrl = (m_current >= 0 && m_current < m_rows.size()) ? m_rows.at(m_current).url : QUrl();
    const QUrl anchorUrl = (m_anchor >= 0 && m_anchor < m_rows.size()) ? m_rows.at(m_anchor).url : QUrl();

    QList<Entry> rows;
    m_grouping = groupingWanted();
    if (isComputer(m_url)) {
        rows = driveEntries();
    } else if (isGallery(m_url)) {
        galleryRows(rows);
    } else if (isHome(m_url)) {
        // Favourites, then Recent newest first: an order of their own.
        const QList<Entry> home = homeEntries();
        for (const Entry &e : home) {
            if (matchesSearch(e)) {
                rows.append(e);
            }
        }
    } else {
        rows.reserve(m_base.size() + m_deep.size());
        const bool searching = !m_searchText.isEmpty();
        const QString here = title();
        for (const Entry &base : std::as_const(m_base)) {
            if (!matchesSearch(base)) {
                continue;
            }
            rows.append(base);
            if (searching) {
                // Search results say which folder they are in.
                rows.last().col3 = here;
            }
        }
        // The search has already chosen these.
        rows.append(m_deep);
    }
    if (!isHome(m_url) && !isGallery(m_url)) {
        for (Entry &e : rows) {
            assignGroup(e);
        }
        std::stable_sort(rows.begin(), rows.end(), [this](const Entry &a, const Entry &b) {
            return lessThan(a, b);
        });
    }
    for (Entry &e : rows) {
        e.selected = selected.contains(e.url);
    }

    beginResetModel();
    m_rows = rows;
    m_current = -1;
    m_anchor = -1;
    for (int i = 0; i < m_rows.size(); ++i) {
        if (m_rows.at(i).url == currentUrl && !currentUrl.isEmpty()) {
            m_current = i;
        }
        if (m_rows.at(i).url == anchorUrl && !anchorUrl.isEmpty()) {
            m_anchor = i;
        }
    }
    endResetModel();

    for (int i = 0; i < m_rows.size(); ++i) {
        takePending(i);
    }
    Q_EMIT countChanged();
    Q_EMIT currentIndexChanged();
    Q_EMIT selectionChanged();
    Q_EMIT groupChanged();
}

bool FolderModel::groupingWanted() const
{
    return m_groupBy > 0 && kind() == QLatin1String("folder") && viewMode() == QLatin1String("details");
}

void FolderModel::assignGroup(Entry &e) const
{
    if (!m_grouping) {
        e.group.clear();
        e.groupRank = 0;
        return;
    }
    switch (m_groupBy) {
    case 1:
        e.group = nameGroup(e.name, &e.groupRank);
        break;
    case 2:
        e.group = dateGroup(e.modified, &e.groupRank);
        break;
    case 3:
        e.group = e.typeName;
        e.groupRank = 0;
        break;
    case 4:
        if (e.isDir) {
            e.group = QCoreApplication::translate("FolderModel", "Folders");
            e.groupRank = -1;
        } else {
            e.group = sizeGroup(e.sizeKey, &e.groupRank);
        }
        break;
    case 5:
        e.groupRank = std::max(0, e.stars);
        e.group = e.groupRank == 0 ? QCoreApplication::translate("FolderModel", "Unrated")
                                   : Format::count(e.groupRank, QCoreApplication::translate("FolderModel", "1 star"), QCoreApplication::translate("FolderModel", "%Ln stars", nullptr, e.groupRank));
        break;
    case 6:
        // An item with several tags goes under all of them together.
        e.group = e.tags.isEmpty() ? QCoreApplication::translate("FolderModel", "Unspecified") : e.tags.join(QStringLiteral("; "));
        e.groupRank = e.tags.isEmpty() ? 1 : 0;
        break;
    default:
        e.group.clear();
        break;
    }
}

QList<FolderModel::Entry> FolderModel::homeEntries() const
{
    QList<Entry> list;
    const Home *home = Home::instance();
    auto where = [](const QUrl &url) {
        if (url.isLocalFile()) {
            return friendlyPath(QFileInfo(url.toLocalFile()).absolutePath());
        }
        return KIO::upUrl(url).toDisplayString(QUrl::PreferLocalFile | QUrl::StripTrailingSlash);
    };
    const auto favourites = home->favourites();
    for (const Home::File &file : favourites) {
        Entry e = makeEntry(KFileItem(file.entry, file.url));
        e.col3 = where(file.url);
        e.group = QCoreApplication::translate("FolderModel", "Favourites");
        list.append(e);
    }
    const auto recent = home->recent();
    for (const Home::File &file : recent) {
        Entry e = makeEntry(KFileItem(file.entry, file.url));
        // When it was opened, which is what puts it here.
        e.col2 = Format::date(file.when);
        e.col2Key = file.when.toSecsSinceEpoch();
        e.col3 = where(file.url);
        e.group = QCoreApplication::translate("FolderModel", "Recent");
        list.append(e);
    }
    return list;
}

bool FolderModel::hiddenAt(int row) const
{
    if (m_collapsed.isEmpty() || row < 0 || row >= m_rows.size()) {
        return false;
    }
    const QString &group = m_rows.at(row).group;
    return !group.isEmpty() && m_collapsed.contains(group);
}

void FolderModel::toggleGroup(const QString &group)
{
    if (group.isEmpty()) {
        return;
    }
    if (!m_collapsed.remove(group)) {
        m_collapsed.insert(group);
        // What folds away stops being selected, so nothing unseen is
        // copied or deleted.
        bool changed = false;
        for (Entry &e : m_rows) {
            if (e.group == group && e.selected) {
                e.selected = false;
                changed = true;
            }
        }
        if (changed) {
            notifySelection();
        }
        if (hiddenAt(m_current)) {
            setCurrentIndex(-1);
        }
    }
    if (!m_rows.isEmpty()) {
        Q_EMIT dataChanged(index(0), index(int(m_rows.size()) - 1), {CollapsedRole});
    }
    Q_EMIT groupChanged();
}

int FolderModel::groupSize(const QString &group) const
{
    return int(std::count_if(m_rows.cbegin(), m_rows.cend(), [&group](const Entry &e) {
        return e.group == group;
    }));
}

void FolderModel::setGroupBy(int by)
{
    by = std::clamp(by, 0, 6);
    if (isComputer(m_url) || isBin(m_url) || isHome(m_url) || isGallery(m_url)) {
        return;
    }
    if (by != m_groupBy) {
        m_groupBy = by;
        // Dates, sizes and ratings read best newest and largest first.
        m_groupDescending = by == 2 || by == 4 || by == 5;
        m_collapsed.clear();
        Settings::instance()->setGroupFor(m_url, m_groupBy, m_groupDescending);
    }
    // Groups show in Details, as the board has them.
    if (by > 0 && viewMode() != QLatin1String("details")) {
        setViewMode(QStringLiteral("details"));
    }
    rebuild();
    loadUserMeta();
}

void FolderModel::setGroupDescending(bool descending)
{
    if (descending != m_groupDescending) {
        m_groupDescending = descending;
        Settings::instance()->setGroupFor(m_url, m_groupBy, m_groupDescending);
        rebuild();
    }
}

void FolderModel::insertEntry(Entry entry)
{
    assignGroup(entry);
    auto pos = std::lower_bound(m_rows.begin(), m_rows.end(), entry, [this](const Entry &a, const Entry &b) {
        return lessThan(a, b);
    });
    const int row = int(pos - m_rows.begin());
    beginInsertRows(QModelIndex(), row, row);
    m_rows.insert(row, entry);
    if (m_current >= row) {
        ++m_current;
    }
    if (m_anchor >= row) {
        ++m_anchor;
    }
    endInsertRows();
    takePending(row);
    Q_EMIT countChanged();
    Q_EMIT currentIndexChanged();
}

void FolderModel::removeUrl(const QUrl &url)
{
    const int row = rowForUrl(url);
    if (row < 0) {
        return;
    }
    const bool wasSelected = m_rows.at(row).selected;
    beginRemoveRows(QModelIndex(), row, row);
    m_rows.removeAt(row);
    if (m_current == row) {
        // Keep the keyboard where it was, on the item that slid up.
        m_current = m_rows.isEmpty() ? -1 : std::min(row, int(m_rows.size()) - 1);
    } else if (m_current > row) {
        --m_current;
    }
    if (m_anchor == row) {
        m_anchor = m_current;
    } else if (m_anchor > row) {
        --m_anchor;
    }
    endRemoveRows();
    Q_EMIT countChanged();
    Q_EMIT currentIndexChanged();
    if (wasSelected) {
        Q_EMIT selectionChanged();
    }
}

void FolderModel::takePending(int row)
{
    if (m_pending.isEmpty()) {
        return;
    }
    Entry &e = m_rows[row];
    if (!m_pending.contains(e.url)) {
        return;
    }
    m_pending.remove(e.url);
    e.selected = true;
    m_current = row;
    m_anchor = row;
    Q_EMIT dataChanged(index(row), index(row), {SelectedRole});
    Q_EMIT currentIndexChanged();
    Q_EMIT selectionChanged();
    if (e.url == m_pendingRename) {
        m_pendingRename.clear();
        Q_EMIT renameRequested(row);
    }
}

void FolderModel::onNewItems(const KFileItemList &items)
{
    // The folder open before Gallery is still watched; its changes are not
    // Gallery's.
    if (isGallery(m_url)) {
        return;
    }
    const qsizetype first = m_base.size();
    m_base.reserve(first + items.size());
    for (const KFileItem &item : items) {
        if (isSystemItem(item.name())) {
            continue;
        }
        m_base.append(makeEntry(item));
    }
    if (m_base.size() == first) {
        return;
    }
    // The first listing arrives in batches; one reset per batch is cheaper
    // than inserting a thousand rows one by one.
    if (m_loading || !m_searchText.isEmpty() || items.size() > 20) {
        rebuild();
        return;
    }
    const bool meta = userMetaWanted();
    for (qsizetype i = first; i < m_base.size(); ++i) {
        if (meta) {
            readUserMeta(m_base[i]);
        }
        insertEntry(m_base.at(i));
    }
}

void FolderModel::onItemsDeleted(const KFileItemList &items)
{
    if (isGallery(m_url)) {
        return;
    }
    for (const KFileItem &item : items) {
        // The open folder itself went away (deleted, or its drive pulled
        // out): step up to the nearest folder that still exists.
        if (item.url().adjusted(QUrl::StripTrailingSlash) == m_url.adjusted(QUrl::StripTrailingSlash) || item.url().isParentOf(m_url)) {
            QUrl target = KIO::upUrl(item.url());
            while (target.isLocalFile() && !QFileInfo::exists(target.toLocalFile()) && target.path() != QStringLiteral("/")) {
                target = KIO::upUrl(target);
            }
            QMetaObject::invokeMethod(this, [this, target] {
                openUrl(target);
            }, Qt::QueuedConnection);
            return;
        }
        for (qsizetype i = 0; i < m_base.size(); ++i) {
            if (m_base.at(i).url == item.url()) {
                m_base.removeAt(i);
                break;
            }
        }
        removeUrl(item.url());
    }
    if (isBin(m_url)) {
        Q_EMIT urlChanged();
    }
}

void FolderModel::onRefreshItems(const QList<QPair<KFileItem, KFileItem>> &items)
{
    if (isGallery(m_url)) {
        return;
    }
    const bool meta = userMetaWanted();
    for (const auto &pair : items) {
        Entry e = makeEntry(pair.second);
        if (meta) {
            readUserMeta(e);
        }
        for (Entry &base : m_base) {
            if (base.url == pair.first.url()) {
                base = e;
                break;
            }
        }
        if (!m_searchText.isEmpty()) {
            continue;
        }
        const int row = rowForUrl(pair.first.url());
        if (row < 0) {
            continue;
        }
        const bool selected = m_rows.at(row).selected;
        const bool current = m_current == row;
        e.selected = selected;
        removeUrl(pair.first.url());
        insertEntry(e);
        if (current) {
            setCurrentIndex(rowForUrl(e.url));
        }
        if (selected) {
            Q_EMIT selectionChanged();
        }
    }
    if (!m_searchText.isEmpty()) {
        rebuild();
    }
}

void FolderModel::onCompleted()
{
    setLoading(false);
    loadDetails();
    loadUserMeta();
    if (isBin(m_url)) {
        Q_EMIT urlChanged();
    }
}

void FolderModel::onJobError(KIO::Job *job)
{
    setLoading(false);
    switch (job->error()) {
    case KIO::ERR_ACCESS_DENIED:
    case KIO::ERR_CANNOT_ENTER_DIRECTORY:
    case KIO::ERR_CANNOT_OPEN_FOR_READING:
        setError(QCoreApplication::translate("FolderModel", "You do not have permission to open this folder."), QString(), m_url.isLocalFile());
        break;
    case KIO::ERR_DOES_NOT_EXIST:
        setError(QCoreApplication::translate("FolderModel", "This folder does not exist any more. It may have been moved or deleted."));
        break;
    case KIO::ERR_IS_FILE:
        setError(QCoreApplication::translate("FolderModel", "This is a file, not a folder."));
        break;
    default:
        setError(QCoreApplication::translate("FolderModel", "Loomra OS could not open this folder."), job->errorString());
        break;
    }
}

void FolderModel::setLoading(bool on)
{
    if (on != m_loading) {
        m_loading = on;
        Q_EMIT loadingChanged();
    }
}

void FolderModel::setError(const QString &text, const QString &detail, bool denied)
{
    if (text != m_error || detail != m_errorDetail || denied != m_denied) {
        m_error = text;
        m_errorDetail = detail;
        m_denied = denied;
        Q_EMIT errorChanged();
    }
}

void FolderModel::setSearchText(const QString &text)
{
    if (text == m_searchText) {
        return;
    }
    const bool wasEmpty = m_searchText.isEmpty();
    m_searchText = text;
    m_query = SearchQuery::parse(text);
    stopSearch();
    m_deep.clear();
    m_searchHits.clear();
    m_searchReadsContents = !text.isEmpty() && (SearchOptions::instance()->fileContents() || SearchJob::indexCovers(m_url, false));
    if (m_searchLimited) {
        m_searchLimited = false;
        Q_EMIT searchingChanged();
    }
    rebuild();
    Q_EMIT searchTextChanged();
    if (wasEmpty != text.isEmpty()) {
        Q_EMIT columnsChanged();
    }
    if (!text.isEmpty() && !isComputer(m_url) && !isBin(m_url) && !isHome(m_url) && !isGallery(m_url)) {
        m_searchDelay.start();
        if (wasEmpty) {
            loadUserMeta();
        }
    }
}

void FolderModel::startSearch()
{
    stopSearch();
    m_deep.clear();
    m_searchHits.clear();
    m_searchLimited = false;
    if (m_searchText.isEmpty()) {
        return;
    }
    // Windows searches the folders inside the current one too, through
    // the index where there is one; matches stream in as found.
    m_searchJob = new SearchJob(m_url, m_searchText, SearchOptions::instance()->fileContents(), Settings::instance()->showHidden(), this);
    connect(m_searchJob, &SearchJob::found, this, &FolderModel::onSearchFound);
    connect(m_searchJob, &SearchJob::finished, this, [this] {
        m_searchLimited = m_searchJob && m_searchJob->limited();
        if (m_searchJob) {
            m_searchJob->deleteLater();
        }
        m_searchJob = nullptr;
        Q_EMIT searchingChanged();
    });
    m_searchJob->start();
    Q_EMIT searchingChanged();
}

void FolderModel::stopSearch()
{
    m_searchDelay.stop();
    if (m_searchJob) {
        m_searchJob->disconnect(this);
        delete m_searchJob;
        m_searchJob = nullptr;
        Q_EMIT searchingChanged();
    }
}

void FolderModel::onSearchFound(const QList<SearchHit> &hits)
{
    bool added = false;
    for (const SearchHit &hit : hits) {
        if (hit.relativeDir.isEmpty()) {
            // Straight inside the folder: already listed, so the search
            // only says it belongs in the results.
            if (!m_searchHits.contains(hit.item.url())) {
                m_searchHits.insert(hit.item.url());
                added = true;
            }
            continue;
        }
        m_deep.append(makeEntry(hit.item, hit.relativeDir));
        added = true;
    }
    if (added) {
        rebuild();
    }
}

int FolderModel::selectedCount() const
{
    int n = 0;
    for (const Entry &e : m_rows) {
        n += e.selected ? 1 : 0;
    }
    return n;
}

QString FolderModel::selectionSize() const
{
    qint64 total = 0;
    bool any = false;
    for (const Entry &e : m_rows) {
        if (e.selected) {
            if (e.isDir) {
                return QString();
            }
            total += std::max<qint64>(0, e.sizeKey);
            any = true;
        }
    }
    return any ? Format::size(total) : QString();
}

void FolderModel::setCurrentIndex(int row)
{
    if (row < -1 || row >= m_rows.size()) {
        row = -1;
    }
    if (row != m_current) {
        m_current = row;
        Q_EMIT currentIndexChanged();
    }
}

void FolderModel::setSortColumn(int column)
{
    column = std::clamp(column, 0, 3 + int(extraColumns().size()));
    if (column == m_sortColumn || isHome(m_url) || isGallery(m_url)) {
        return;
    }
    m_sortColumn = column;
    // Dates, sizes and lengths read best newest and largest first.
    const QString extra = column >= 4 ? m_extra.value(column - 4) : QString();
    m_descending = column == 1 || column == 3 || (column >= 4 && extra != QLatin1String("authors") && extra != QLatin1String("tags"));
    Settings::instance()->setSortFor(m_url, m_sortColumn, m_descending);
    rebuild();
    Q_EMIT sortChanged();
}

void FolderModel::setSortDescending(bool descending)
{
    if (descending != m_descending) {
        m_descending = descending;
        Settings::instance()->setSortFor(m_url, m_sortColumn, m_descending);
        rebuild();
        Q_EMIT sortChanged();
    }
}

void FolderModel::notifySelection(int first, int last)
{
    if (m_rows.isEmpty()) {
        Q_EMIT selectionChanged();
        return;
    }
    if (first < 0) {
        first = 0;
        last = int(m_rows.size()) - 1;
    }
    Q_EMIT dataChanged(index(first), index(last), {SelectedRole});
    Q_EMIT selectionChanged();
}

void FolderModel::select(int row, int modifiers)
{
    if (row < 0 || row >= m_rows.size()) {
        return;
    }
    const bool ctrl = modifiers & Qt::ControlModifier;
    const bool shift = modifiers & Qt::ShiftModifier;
    if (shift && m_anchor >= 0 && m_anchor < m_rows.size()) {
        const int from = std::min(m_anchor, row);
        const int to = std::max(m_anchor, row);
        for (int i = 0; i < m_rows.size(); ++i) {
            if (i >= from && i <= to) {
                m_rows[i].selected = true;
            } else if (!ctrl) {
                m_rows[i].selected = false;
            }
        }
    } else if (ctrl) {
        m_rows[row].selected = !m_rows[row].selected;
        m_anchor = row;
    } else {
        for (Entry &e : m_rows) {
            e.selected = false;
        }
        m_rows[row].selected = true;
        m_anchor = row;
    }
    setCurrentIndex(row);
    notifySelection();
}

void FolderModel::moveCurrent(int row, int modifiers)
{
    if (m_rows.isEmpty()) {
        return;
    }
    row = std::clamp(row, 0, int(m_rows.size()) - 1);
    // The keyboard steps over the items of a folded group.
    if (hiddenAt(row)) {
        const int step = row >= m_current ? 1 : -1;
        int to = row;
        while (hiddenAt(to)) {
            to += step;
        }
        if (to < 0 || to >= m_rows.size()) {
            to = row;
            while (hiddenAt(to)) {
                to -= step;
            }
        }
        if (to < 0 || to >= m_rows.size()) {
            return;
        }
        row = to;
    }
    if ((modifiers & Qt::ControlModifier) && !(modifiers & Qt::ShiftModifier)) {
        setCurrentIndex(row);
        return;
    }
    select(row, modifiers);
}

void FolderModel::selectRows(const QList<int> &rows, bool additive)
{
    QSet<int> wanted(rows.cbegin(), rows.cend());
    for (int i = 0; i < m_rows.size(); ++i) {
        if (wanted.contains(i)) {
            m_rows[i].selected = true;
        } else if (!additive) {
            m_rows[i].selected = false;
        }
    }
    if (!rows.isEmpty()) {
        setCurrentIndex(rows.constLast());
        m_anchor = rows.constFirst();
    }
    notifySelection();
}

void FolderModel::selectAll()
{
    for (Entry &e : m_rows) {
        e.selected = e.group.isEmpty() || !m_collapsed.contains(e.group);
    }
    notifySelection();
}

void FolderModel::clearSelection()
{
    bool any = false;
    for (Entry &e : m_rows) {
        any = any || e.selected;
        e.selected = false;
    }
    if (any) {
        notifySelection();
    }
}

void FolderModel::invertSelection()
{
    for (Entry &e : m_rows) {
        e.selected = !e.selected;
    }
    notifySelection();
}

bool FolderModel::isSelected(int row) const
{
    return row >= 0 && row < m_rows.size() && m_rows.at(row).selected;
}

QList<QUrl> FolderModel::selectedUrls() const
{
    QList<QUrl> urls;
    for (const Entry &e : m_rows) {
        if (e.selected && !e.isDrive) {
            urls.append(e.url);
        }
    }
    return urls;
}

bool FolderModel::selectionHasFolders() const
{
    for (const Entry &e : m_rows) {
        if (e.selected && e.isDir) {
            return true;
        }
    }
    return false;
}

QUrl FolderModel::urlAt(int row) const
{
    return row >= 0 && row < m_rows.size() ? m_rows.at(row).url : QUrl();
}

bool FolderModel::isDirAt(int row) const
{
    return row >= 0 && row < m_rows.size() && m_rows.at(row).isDir;
}

bool FolderModel::isDriveAt(int row) const
{
    return row >= 0 && row < m_rows.size() && m_rows.at(row).isDrive;
}

QString FolderModel::fileNameAt(int row) const
{
    return row >= 0 && row < m_rows.size() ? m_rows.at(row).fileName : QString();
}

QString FolderModel::nameAt(int row) const
{
    return row >= 0 && row < m_rows.size() ? m_rows.at(row).name : QString();
}

QString FolderModel::udiAt(int row) const
{
    return row >= 0 && row < m_rows.size() ? m_rows.at(row).udi : QString();
}

bool FolderModel::isRemovableAt(int row) const
{
    return row >= 0 && row < m_rows.size() && m_rows.at(row).removable;
}

QString FolderModel::iconAt(int row) const
{
    return row >= 0 && row < m_rows.size() ? m_rows.at(row).icon : QString();
}

QString FolderModel::mimeAt(int row) const
{
    return row >= 0 && row < m_rows.size() ? m_rows.at(row).mime : QString();
}

int FolderModel::rowForUrl(const QUrl &url) const
{
    for (int i = 0; i < m_rows.size(); ++i) {
        if (m_rows.at(i).url == url) {
            return i;
        }
    }
    return -1;
}

int FolderModel::findPrefix(const QString &prefix, int from) const
{
    const int n = int(m_rows.size());
    for (int k = 0; k < n; ++k) {
        const int i = (from + k) % n;
        if (m_rows.at(i).name.startsWith(prefix, Qt::CaseInsensitive)) {
            return i;
        }
    }
    return -1;
}

void FolderModel::selectWhenListed(const QList<QUrl> &urls, bool rename)
{
    bool cleared = false;
    for (const QUrl &url : urls) {
        const int row = rowForUrl(url);
        if (!cleared) {
            clearSelection();
            cleared = true;
        }
        if (rename && url == urls.constFirst()) {
            m_pendingRename = url;
        }
        if (row >= 0) {
            m_pending.insert(url);
            takePending(row);
        } else {
            m_pending.insert(url);
        }
    }
}

QStringList FolderModel::completions(const QString &input) const
{
    // Up to the last slash is the folder to look in, the rest the start of
    // a name inside it. With no slash, it is a name in the open folder.
    const auto slash = input.lastIndexOf(QLatin1Char('/'));
    const QString typedFolder = input.left(slash + 1);
    const QString start = input.mid(slash + 1);
    QString path;
    if (typedFolder.startsWith(QLatin1String("~/"))) {
        path = homePath() + typedFolder.mid(1);
    } else if (typedFolder.startsWith(QLatin1Char('/'))) {
        path = typedFolder;
    } else if (m_url.isLocalFile() && !input.isEmpty() && !input.contains(QLatin1String(":/"))) {
        path = QDir(m_url.toLocalFile()).filePath(typedFolder);
    } else {
        return {};
    }
    const QDir dir(path);
    if (!dir.exists()) {
        return {};
    }
    QDir::Filters filters = QDir::Dirs | QDir::NoDotAndDotDot;
    if (Settings::instance()->showHidden() || start.startsWith(QLatin1Char('.'))) {
        filters |= QDir::Hidden;
    }
    QStringList names = dir.entryList(filters);
    names.removeIf([&start](const QString &name) {
        return isSystemItem(name) || !name.startsWith(start, Qt::CaseInsensitive) || name == start;
    });
    std::sort(names.begin(), names.end(), [this](const QString &a, const QString &b) {
        return m_collator.compare(a, b) < 0;
    });
    QStringList list;
    for (const QString &name : std::as_const(names)) {
        if (list.size() >= 8) {
            break;
        }
        list.append(typedFolder + name);
    }
    return list;
}

QVariantList FolderModel::subfolders(const QUrl &url) const
{
    QVariantList list;
    if (url == computerUrl()) {
        const auto drives = Drives::instance()->list();
        for (const Drive &drive : drives) {
            if (drive.mounted) {
                list.append(QVariantMap{{QStringLiteral("name"), drive.name}, {QStringLiteral("url"), QUrl::fromLocalFile(drive.mountPath)}});
            }
        }
        return list;
    }
    if (!url.isLocalFile()) {
        return list;
    }
    QDir::Filters filters = QDir::Dirs | QDir::NoDotAndDotDot;
    if (Settings::instance()->showHidden()) {
        filters |= QDir::Hidden;
    }
    QDir dir(url.toLocalFile());
    QStringList names = dir.entryList(filters);
    names.removeIf(isSystemItem);
    std::sort(names.begin(), names.end(), [this](const QString &a, const QString &b) {
        return m_collator.compare(a, b) < 0;
    });
    for (const QString &name : std::as_const(names)) {
        if (list.size() >= 40) {
            break;
        }
        list.append(QVariantMap{{QStringLiteral("name"), name}, {QStringLiteral("url"), QUrl::fromLocalFile(dir.filePath(name))}});
    }
    return list;
}
