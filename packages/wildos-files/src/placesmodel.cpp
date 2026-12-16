#include "placesmodel.h"

#include "drives.h"
#include "fileops.h"
#include "gallery.h"
#include "foldermodel.h"
#include "home.h"
#include "settings.h"

#include <QCoreApplication>
#include <QFile>
#include <QDir>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>

#include <algorithm>

namespace
{
// Network folders Files opens through KIO: a NAS or another PC's share
// (smb), and servers over SSH, WebDAV or FTP.
bool isNetwork(const QUrl &url)
{
    static const QStringList schemes{QStringLiteral("smb"), QStringLiteral("sftp"), QStringLiteral("fish"), QStringLiteral("webdav"),
                                     QStringLiteral("webdavs"), QStringLiteral("ftp"), QStringLiteral("nfs")};
    return url.isValid() && !url.host().isEmpty() && schemes.contains(url.scheme());
}

// How a pinned folder is stored: a clean local path, or a network address
// without a password, which KIO keeps in the wallet instead.
// The linked phone's name, from the phone link's own list, or empty.
// Read from the file, so Files never starts the phone link itself.
QString linkedPhone()
{
    QFile file(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/wildos-link/devices.json"));
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    for (const QJsonValue &value : QJsonDocument::fromJson(file.readAll()).array()) {
        const QJsonObject device = value.toObject();
        if (device.value(QStringLiteral("type")).toString() == QLatin1String("phone")) {
            const QString name = device.value(QStringLiteral("name")).toString();
            return name.isEmpty() ? QCoreApplication::translate("PlacesModel", "Phone") : name;
        }
    }
    return {};
}

QString pinAddress(const QUrl &url)
{
    if (url.isLocalFile()) {
        return QUrl::fromLocalFile(QDir::cleanPath(url.toLocalFile())).toString();
    }
    return url.adjusted(QUrl::RemovePassword | QUrl::StripTrailingSlash | QUrl::NormalizePathSegments).toString();
}
}

PlacesModel *PlacesModel::create(QQmlEngine *, QJSEngine *)
{
    static PlacesModel *model = new PlacesModel;
    QJSEngine::setObjectOwnership(model, QJSEngine::CppOwnership);
    return model;
}

PlacesModel::PlacesModel(QObject *parent)
    : QAbstractListModel(parent)
{
    reload();
    connect(Drives::instance(), &Drives::changed, this, &PlacesModel::reload);
    // A phone paired or unpaired while Files is open.
    const QString linkDir = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/wildos-link");
    if (QFileInfo::exists(linkDir)) {
        auto *watcher = new QFileSystemWatcher({linkDir}, this);
        connect(watcher, &QFileSystemWatcher::directoryChanged, this, [this] {
            const bool shown = std::any_of(m_places.cbegin(), m_places.cend(), [](const Place &p) {
                return p.kind == QLatin1String("phone");
            });
            if (shown != !linkedPhone().isEmpty()) {
                reload();
            }
        });
    }
    connect(FileOps::instance(), &FileOps::binCountChanged, this, [this] {
        for (int i = 0; i < m_places.size(); ++i) {
            if (m_places.at(i).kind == QStringLiteral("bin")) {
                Q_EMIT dataChanged(index(i), index(i), {IconRole});
            }
        }
    });
}

void PlacesModel::reload()
{
    QList<Place> places;
    auto folder = [&places](const QString &name, const QString &icon, QStandardPaths::StandardLocation location) {
        const QString path = QStandardPaths::writableLocation(location);
        // An XDG folder that points at Home itself (common for Desktop on
        // minimal setups) would be a second Home; leave it out.
        if (path.isEmpty() || (location != QStandardPaths::HomeLocation && QDir::cleanPath(path) == QDir::homePath())) {
            return;
        }
        places.append({name, icon, QUrl::fromLocalFile(path), QStringLiteral("place"), QString(), false});
    };
    // Home is the page of Quick access, Favourites and Recent, as in File
    // Explorer; the home folder itself goes by its own name, as Windows
    // shows the user folder.
    places.append({QCoreApplication::translate("PlacesModel", "Home"), QStringLiteral("home"), Home::pageUrl(), QStringLiteral("home"), QString(), false});
    // Every picture and video in one place, under Home as on Windows 11.
    places.append({QCoreApplication::translate("PlacesModel", "Gallery"), QStringLiteral("image"), Gallery::pageUrl(), QStringLiteral("gallery"), QString(), false});
    places.append({QDir::home().dirName(), QStringLiteral("account"), QUrl::fromLocalFile(QDir::homePath()), QStringLiteral("place"), QString(), false});
    folder(QCoreApplication::translate("PlacesModel", "Desktop"), QStringLiteral("desktop"), QStandardPaths::DesktopLocation);
    folder(QCoreApplication::translate("PlacesModel", "Documents"), QStringLiteral("document"), QStandardPaths::DocumentsLocation);
    folder(QCoreApplication::translate("PlacesModel", "Downloads"), QStringLiteral("download"), QStandardPaths::DownloadLocation);
    folder(QCoreApplication::translate("PlacesModel", "Pictures"), QStringLiteral("pictures"), QStandardPaths::PicturesLocation);
    folder(QCoreApplication::translate("PlacesModel", "Music"), QStringLiteral("music"), QStandardPaths::MusicLocation);
    folder(QCoreApplication::translate("PlacesModel", "Videos"), QStringLiteral("videos"), QStandardPaths::MoviesLocation);
    const QStringList pinned = Settings::instance()->pinnedPlaces();
    for (const QString &address : pinned) {
        const QUrl url(address);
        if (isNetwork(url)) {
            // A share is named after its folder, as Windows names a pinned
            // network folder; the NAS itself by its own name.
            const QString folder = url.adjusted(QUrl::StripTrailingSlash).fileName();
            places.append({folder.isEmpty() ? url.host() : folder, QStringLiteral("server"), url, QStringLiteral("pinned"), QString(), false});
            continue;
        }
        if (!url.isLocalFile()) {
            continue;
        }
        const QString path = QDir::cleanPath(url.toLocalFile());
        const QString name = QFileInfo(path).fileName();
        places.append({name.isEmpty() ? path : name, QStringLiteral("folder"), QUrl::fromLocalFile(path), QStringLiteral("pinned"), QString(), false});
    }
    places.append({QString(), QString(), QUrl(), QStringLiteral("separator"), QString(), false});
    const auto drives = Drives::instance()->list();
    // Cloud drives sit above This computer, where File Explorer puts OneDrive.
    for (const Drive &drive : drives) {
        if (drive.kind == QLatin1String("cloud")) {
            places.append({drive.name, drive.lineIcon, drive.target(), QStringLiteral("drive"), drive.udi, false});
        }
    }
    places.append({QCoreApplication::translate("PlacesModel", "This computer"), QStringLiteral("computer"), FolderModel::computerUrl(), QStringLiteral("computer"), QString(), false});
    // The linked phone's shared folders, read-only, through phone:/.
    if (const QString phone = linkedPhone(); !phone.isEmpty()) {
        places.append({phone, QStringLiteral("phone"), QUrl(QStringLiteral("phone:/")), QStringLiteral("phone"), QString(), false});
    }
    for (const Drive &drive : drives) {
        if (drive.system || drive.kind == QLatin1String("cloud")) {
            continue;
        }
        const QUrl url = drive.target();
        places.append({drive.name, drive.lineIcon, url, QStringLiteral("drive"), drive.udi, drive.removable});
    }
    places.append({QCoreApplication::translate("PlacesModel", "Recycle Bin"), QStringLiteral("bin"), FolderModel::binUrl(), QStringLiteral("bin"), QString(), false});

    beginResetModel();
    m_places = places;
    endResetModel();
    ++m_revision;
    Q_EMIT revisionChanged();
}

int PlacesModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_places.size());
}

QHash<int, QByteArray> PlacesModel::roleNames() const
{
    return {
        {NameRole, "name"},
        {IconRole, "iconName"},
        {UrlRole, "url"},
        {KindRole, "kind"},
        {UdiRole, "udi"},
        {RemovableRole, "removable"},
    };
}

QVariant PlacesModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_places.size()) {
        return {};
    }
    const Place &p = m_places.at(index.row());
    switch (role) {
    case NameRole:
        return p.name;
    case IconRole:
        if (p.kind == QStringLiteral("bin")) {
            return FileOps::instance()->binCount() > 0 ? QStringLiteral("bin-full") : QStringLiteral("bin");
        }
        return p.icon;
    case UrlRole:
        return p.url;
    case KindRole:
        return p.kind;
    case UdiRole:
        return p.udi;
    case RemovableRole:
        return p.removable;
    }
    return {};
}

int PlacesModel::rowFor(const QUrl &url) const
{
    const QUrl clean = url.adjusted(QUrl::StripTrailingSlash);
    for (int i = 0; i < m_places.size(); ++i) {
        const QUrl place = m_places.at(i).url.adjusted(QUrl::StripTrailingSlash);
        if (!place.isEmpty() && place == clean) {
            return i;
        }
    }
    if (url.scheme() == QStringLiteral("trash")) {
        for (int i = 0; i < m_places.size(); ++i) {
            if (m_places.at(i).kind == QStringLiteral("bin")) {
                return i;
            }
        }
    }
    return -1;
}

QVariantMap PlacesModel::get(int row) const
{
    if (row < 0 || row >= m_places.size()) {
        return {};
    }
    const Place &p = m_places.at(row);
    return {
        {QStringLiteral("name"), p.name},
        {QStringLiteral("iconName"), p.icon},
        {QStringLiteral("url"), p.url},
        {QStringLiteral("kind"), p.kind},
        {QStringLiteral("udi"), p.udi},
        {QStringLiteral("removable"), p.removable},
    };
}

bool PlacesModel::canPin(const QUrl &url) const
{
    if (rowFor(url) >= 0) {
        return false;
    }
    return isNetwork(url) || (url.isLocalFile() && QFileInfo(url.toLocalFile()).isDir());
}

bool PlacesModel::isPinned(const QUrl &url) const
{
    const int row = rowFor(url);
    return row >= 0 && m_places.at(row).kind == QStringLiteral("pinned");
}

void PlacesModel::pin(const QUrl &url)
{
    if (!canPin(url)) {
        return;
    }
    QStringList pinned = Settings::instance()->pinnedPlaces();
    pinned.append(pinAddress(url));
    Settings::instance()->setPinnedPlaces(pinned);
    reload();
    // Quick access on Home shows the same pins.
    Home::instance()->refresh();
}

void PlacesModel::unpin(const QUrl &url)
{
    if (!isPinned(url)) {
        return;
    }
    QStringList pinned = Settings::instance()->pinnedPlaces();
    pinned.removeAll(pinAddress(m_places.at(rowFor(url)).url));
    Settings::instance()->setPinnedPlaces(pinned);
    reload();
    // Quick access on Home shows the same pins.
    Home::instance()->refresh();
}

int PlacesModel::pinCount() const
{
    return int(std::count_if(m_places.cbegin(), m_places.cend(), [](const Place &p) {
        return p.kind == QLatin1String("pinned");
    }));
}

int PlacesModel::firstPinRow() const
{
    // The pins sit right above the first divider.
    for (int i = 0; i < m_places.size(); ++i) {
        if (m_places.at(i).kind == QLatin1String("separator")) {
            return i - pinCount();
        }
    }
    return -1;
}

QStringList PlacesModel::pinOrder() const
{
    QStringList order;
    for (const Place &p : m_places) {
        if (p.kind == QLatin1String("pinned")) {
            order.append(pinAddress(p.url));
        }
    }
    return order;
}

void PlacesModel::savePins(const QStringList &order)
{
    // Pins the sidebar cannot show right now keep their place at the end,
    // so rearranging never loses one.
    QStringList pinned = order;
    const QStringList stored = Settings::instance()->pinnedPlaces();
    for (const QString &address : stored) {
        if (!order.contains(pinAddress(QUrl(address)))) {
            pinned.append(address);
        }
    }
    Settings::instance()->setPinnedPlaces(pinned);
    // Quick access on Home shows the same pins in the same order.
    Home::instance()->refresh();
}

void PlacesModel::movePin(int from, int to)
{
    const int count = pinCount();
    const int first = firstPinRow();
    if (from < 0 || from >= count || to < 0 || to >= count || from == to) {
        return;
    }
    // A move rather than a reload, so the sidebar keeps its place, focus
    // and scroll.
    beginMoveRows(QModelIndex(), first + from, first + from, QModelIndex(), first + (to > from ? to + 1 : to));
    m_places.move(first + from, first + to);
    endMoveRows();
    ++m_revision;
    Q_EMIT revisionChanged();
    savePins(pinOrder());
}

bool PlacesModel::canPinAll(const QList<QUrl> &urls) const
{
    if (urls.isEmpty()) {
        return false;
    }
    return std::all_of(urls.cbegin(), urls.cend(), [this](const QUrl &url) {
        return isPinned(url) || canPin(url);
    });
}

void PlacesModel::pinAt(const QList<QUrl> &urls, int position)
{
    QStringList order = pinOrder();
    position = std::clamp(position, 0, int(order.size()));
    bool changed = false;
    for (const QUrl &url : urls) {
        QString address;
        if (isPinned(url)) {
            // Already a pin: it moves to where it was dropped.
            address = pinAddress(m_places.at(rowFor(url)).url);
            const int at = int(order.indexOf(address));
            if (at < 0) {
                continue;
            }
            order.removeAt(at);
            if (at < position) {
                --position;
            }
        } else if (canPin(url)) {
            address = pinAddress(url);
            if (order.contains(address)) {
                continue;
            }
        } else {
            continue;
        }
        order.insert(position++, address);
        changed = true;
    }
    if (!changed) {
        return;
    }
    savePins(order);
    reload();
}

void PlacesModel::mount(const QString &udi)
{
    Drives::instance()->mount(udi);
}
