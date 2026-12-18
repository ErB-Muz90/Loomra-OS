#include "foldertree.h"
#include "regionlocale.h"

#include "drives.h"
#include "placesmodel.h"
#include "settings.h"

#include <KConfigGroup>
#include <KCoreDirLister>
#include <KIO/Job>
#include <KIO/SimpleJob>
#include <KSharedConfig>
#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QPointer>
#include <QStandardPaths>
#include <QTimer>
#include <QtConcurrentRun>

#include <algorithm>
#include <functional>

namespace
{
const QString desktopRootKey = QStringLiteral("desktop-root|");

// What this session has opened in the navigation pane, shared by every
// window, so a new window opens with the same folders showing.
QSet<QString> &expandedKeys()
{
    static QSet<QString> keys;
    return keys;
}

QUrl clean(const QUrl &url)
{
    return url.adjusted(QUrl::StripTrailingSlash);
}

bool sameUrl(const QUrl &a, const QUrl &b)
{
    return clean(a) == clean(b);
}

bool coversUrl(const QUrl &folder, const QUrl &url)
{
    return sameUrl(folder, url) || clean(folder).isParentOf(url);
}

// The same folders the file view leaves out.
bool isSystemFolder(const QString &name)
{
    static const QStringList names = {QStringLiteral("$RECYCLE.BIN"), QStringLiteral("System Volume Information"), QStringLiteral("lost+found")};
    return names.contains(name, Qt::CaseInsensitive);
}

// The standard folders keep their own icons wherever they show up in the
// tree, as on Windows.
QString folderIcon(const QUrl &url)
{
    if (!url.isLocalFile()) {
        return QStringLiteral("folder");
    }
    static const QList<QPair<QStandardPaths::StandardLocation, QString>> standard{
        {QStandardPaths::DesktopLocation, QStringLiteral("desktop")},
        {QStandardPaths::DocumentsLocation, QStringLiteral("document")},
        {QStandardPaths::DownloadLocation, QStringLiteral("download")},
        {QStandardPaths::PicturesLocation, QStringLiteral("pictures")},
        {QStandardPaths::MusicLocation, QStringLiteral("music")},
        {QStandardPaths::MoviesLocation, QStringLiteral("videos")},
    };
    const QString path = QDir::cleanPath(url.toLocalFile());
    for (const auto &[location, icon] : standard) {
        const QString standardPath = QStandardPaths::writableLocation(location);
        if (!standardPath.isEmpty() && QDir::cleanPath(standardPath) == path && path != QDir::homePath()) {
            return icon;
        }
    }
    return QStringLiteral("folder");
}

// Places whose folders can be listed: everything with an address KIO can
// open, not Home's page, the Gallery, This computer or the Recycle Bin.
bool isListable(const QString &kind, const QUrl &url)
{
    if (!url.isValid() || url.isEmpty() || url.scheme() == QLatin1String("wildos") || url.scheme() == QLatin1String("trash")) {
        return false;
    }
    return kind != QLatin1String("separator") && kind != QLatin1String("home") && kind != QLatin1String("bin");
}
}

NavigationPane *NavigationPane::instance()
{
    static NavigationPane *pane = new NavigationPane;
    return pane;
}

NavigationPane *NavigationPane::create(QQmlEngine *, QJSEngine *)
{
    auto pane = instance();
    QJSEngine::setObjectOwnership(pane, QJSEngine::CppOwnership);
    return pane;
}

NavigationPane::NavigationPane(QObject *parent)
    : QObject(parent)
{
    const KConfigGroup group(KSharedConfig::openConfig(QStringLiteral("wildosfilesrc")), QStringLiteral("NavigationPane"));
    m_expandToOpen = group.readEntry("ExpandToOpenFolder", false);
    m_showAll = group.readEntry("ShowAllFolders", false);
}

void NavigationPane::setExpandToOpen(bool on)
{
    if (on == m_expandToOpen) {
        return;
    }
    m_expandToOpen = on;
    KConfigGroup group(KSharedConfig::openConfig(QStringLiteral("wildosfilesrc")), QStringLiteral("NavigationPane"));
    group.writeEntry("ExpandToOpenFolder", on);
    group.sync();
    Q_EMIT changed();
}

void NavigationPane::setShowAll(bool on)
{
    if (on == m_showAll) {
        return;
    }
    m_showAll = on;
    // Desktop opens the first time it appears, as it does on Windows.
    if (on) {
        expandedKeys().insert(desktopRootKey);
    }
    KConfigGroup group(KSharedConfig::openConfig(QStringLiteral("wildosfilesrc")), QStringLiteral("NavigationPane"));
    group.writeEntry("ShowAllFolders", on);
    group.sync();
    Q_EMIT changed();
}

FolderTree::FolderTree(QObject *parent)
    : QAbstractListModel(parent)
    , m_lister(new KCoreDirLister(this))
{
    m_collator.setLocale(RegionLocale::collation());
    m_collator.setNumericMode(true);
    m_collator.setCaseSensitivity(Qt::CaseInsensitive);

    m_lister->setAutoErrorHandlingEnabled(false);
    m_lister->setDirOnlyMode(true);
    m_lister->setDelayedMimeTypes(true);
    m_lister->setShowHiddenFiles(Settings::instance()->showHidden());
    connect(m_lister, &KCoreDirLister::itemsAdded, this, &FolderTree::onItemsAdded);
    connect(m_lister, &KCoreDirLister::itemsDeleted, this, &FolderTree::onItemsDeleted);
    connect(m_lister, &KCoreDirLister::refreshItems, this, &FolderTree::onRefreshItems);
    connect(m_lister, &KCoreDirLister::listingDirCompleted, this, &FolderTree::onCompleted);
    connect(m_lister, &KCoreDirLister::clearDir, this, &FolderTree::onClearDir);
    connect(m_lister, &KCoreDirLister::jobError, this, &FolderTree::onJobError);

    m_checkTimer.setSingleShot(true);
    m_checkTimer.setInterval(0);
    connect(&m_checkTimer, &QTimer::timeout, this, &FolderTree::runChecks);

    PlacesModel *places = PlacesModel::create(nullptr, nullptr);
    connect(places, &QAbstractItemModel::modelReset, this, &FolderTree::rebuild);
    connect(places, &QAbstractItemModel::rowsMoved, this, [this](const QModelIndex &, int start, int, const QModelIndex &, int destination) {
        onPlacesMoved(start, destination);
    });
    connect(places, &QAbstractItemModel::dataChanged, this, [this, places](const QModelIndex &topLeft, const QModelIndex &bottomRight) {
        forEach([&](Node *node) {
            if (node->place >= topLeft.row() && node->place <= bottomRight.row()) {
                const QModelIndex at = places->index(node->place);
                node->name = at.data(PlacesModel::NameRole).toString();
                node->icon = at.data(PlacesModel::IconRole).toString();
                changed(node, {NameRole, IconRole});
            }
        });
    });
    connect(NavigationPane::instance(), &NavigationPane::changed, this, [this] {
        if (NavigationPane::instance()->showAll() != m_showAll) {
            rebuild();
        }
    });
    connect(Settings::instance(), &Settings::showHiddenChanged, this, [this] {
        m_lister->setShowHiddenFiles(Settings::instance()->showHidden());
        m_hasSubfolders.clear();
        m_lister->emitChanges();
        forEach([this](Node *node) {
            if (!node->listed) {
                queueCheck(node->url);
            }
        });
    });

    rebuild();
}

FolderTree::~FolderTree() = default;

template<typename F>
void FolderTree::forEach(F &&f) const
{
    std::function<void(Node *)> walk = [&](Node *node) {
        f(node);
        for (const auto &child : node->children) {
            walk(child.get());
        }
    };
    for (const auto &root : m_roots) {
        walk(root.get());
    }
}

std::unique_ptr<FolderTree::Node> FolderTree::placeNode(int row, Node *parent) const
{
    PlacesModel *places = PlacesModel::create(nullptr, nullptr);
    const QModelIndex at = places->index(row);
    auto node = std::make_unique<Node>();
    node->name = at.data(PlacesModel::NameRole).toString();
    node->icon = at.data(PlacesModel::IconRole).toString();
    node->url = at.data(PlacesModel::UrlRole).toUrl();
    node->kind = at.data(PlacesModel::KindRole).toString();
    node->udi = at.data(PlacesModel::UdiRole).toString();
    node->removable = at.data(PlacesModel::RemovableRole).toBool();
    node->place = row;
    node->parent = parent;
    node->depth = parent ? parent->depth + 1 : 0;
    node->key = node->kind + QLatin1Char('|') + node->url.toString();
    node->listable = isListable(node->kind, node->url);
    if (node->kind == QLatin1String("computer")) {
        addDrives(node.get());
    }
    return node;
}

std::unique_ptr<FolderTree::Node> FolderTree::fixedNode(const QString &name, const QString &icon, const QUrl &url, const QString &kind, Node *parent) const
{
    auto node = std::make_unique<Node>();
    node->name = name;
    node->icon = icon;
    node->url = url;
    node->kind = kind;
    node->parent = parent;
    node->depth = parent ? parent->depth + 1 : 0;
    node->key = (parent ? parent->key + QLatin1Char('\n') : QString()) + kind + QLatin1Char('|') + url.toString();
    node->listable = isListable(kind, url);
    return node;
}

// This computer opens to its drives, the system disk first, as This PC
// opens to C: and the rest.
void FolderTree::addDrives(Node *computer) const
{
    const auto drives = Drives::instance()->list();
    for (const Drive &drive : drives) {
        const QUrl url = drive.target();
        auto node = fixedNode(drive.name, drive.lineIcon, url, QStringLiteral("drive"), computer);
        node->udi = drive.udi;
        node->removable = drive.removable;
        node->key = computer->key + QLatin1Char('\n') + QStringLiteral("drive|") + drive.udi;
        computer->children.push_back(std::move(node));
    }
    computer->fixed = int(computer->children.size());
    computer->listed = true;
    computer->subfolders = computer->fixed > 0 ? Subfolders::Yes : Subfolders::No;
}

void FolderTree::rebuild()
{
    PlacesModel *places = PlacesModel::create(nullptr, nullptr);
    m_showAll = NavigationPane::instance()->showAll();
    m_quiet = true;
    beginResetModel();

    // The lister keeps the folders it holds until the new tree has taken
    // what it still shows, so nothing is listed twice.
    m_listening.clear();
    m_roots.clear();
    m_rows.clear();

    const int count = places->rowCount();
    int separator = count;
    for (int row = 0; row < count; ++row) {
        if (places->index(row).data(PlacesModel::KindRole).toString() == QLatin1String("separator")) {
            separator = row;
            break;
        }
    }
    for (int row = 0; row <= separator && row < count; ++row) {
        m_roots.push_back(placeNode(row, nullptr));
    }
    if (m_showAll) {
        // Show all folders: Desktop at the top of everything, with the
        // home folder, This computer and the rest of the places inside
        // it, then Desktop's own folders, as Windows lays it out.
        const QString desktopPath = QStandardPaths::writableLocation(QStandardPaths::DesktopLocation);
        const bool ownDesktop = !desktopPath.isEmpty() && QDir::cleanPath(desktopPath) != QDir::homePath();
        auto desktop = fixedNode(QCoreApplication::translate("FolderTree", "Desktop"), QStringLiteral("desktop"),
                                 ownDesktop ? QUrl::fromLocalFile(desktopPath) : QUrl(), QStringLiteral("folder"), nullptr);
        desktop->key = desktopRootKey;
        desktop->children.push_back(fixedNode(QDir::home().dirName(), QStringLiteral("account"), QUrl::fromLocalFile(QDir::homePath()), QStringLiteral("place"), desktop.get()));
        for (int row = separator + 1; row < count; ++row) {
            if (places->index(row).data(PlacesModel::KindRole).toString() != QLatin1String("separator")) {
                desktop->children.push_back(placeNode(row, desktop.get()));
            }
        }
        desktop->fixed = int(desktop->children.size());
        desktop->subfolders = Subfolders::Yes;
        m_roots.push_back(std::move(desktop));
    } else {
        for (int row = separator + 1; row < count; ++row) {
            m_roots.push_back(placeNode(row, nullptr));
        }
    }

    for (const auto &root : m_roots) {
        applyExpansion(root.get());
    }
    for (const auto &root : m_roots) {
        flatten(root.get(), m_rows);
    }
    endResetModel();
    m_quiet = false;

    const QSet<QUrl> held = m_open;
    for (const QUrl &url : held) {
        if (!m_listening.contains(url)) {
            release(url);
        }
    }
    forEach([this](Node *node) {
        if (node->listed || !node->url.isLocalFile()) {
            return;
        }
        const auto known = m_hasSubfolders.constFind(clean(node->url));
        if (known == m_hasSubfolders.cend()) {
            queueCheck(node->url);
        } else if (node->fixed == 0) {
            node->subfolders = *known ? Subfolders::Yes : Subfolders::No;
            changed(node, {ExpandableRole});
        }
    });
    bump();
    continueReveal();
}

void FolderTree::applyExpansion(Node *node)
{
    if (expandable(node) && expandedKeys().contains(node->key)) {
        setExpanded(node, true);
    }
}

void FolderTree::renumberPlaces()
{
    int next = 0;
    for (const auto &root : m_roots) {
        if (root->place >= 0) {
            root->place = next++;
        } else if (root->key == desktopRootKey) {
            for (const auto &child : root->children) {
                if (child->place >= 0) {
                    child->place = next++;
                }
            }
        }
    }
}

// A pin dragged to another place: its rows and everything open under it
// move together, so the pane keeps its scroll and focus.
void FolderTree::onPlacesMoved(int start, int destination)
{
    auto rootIndex = [this](int place) {
        for (size_t i = 0; i < m_roots.size(); ++i) {
            if (m_roots[i]->place == place) {
                return int(i);
            }
        }
        return -1;
    };
    const int from = rootIndex(start);
    const int to = rootIndex(destination);
    if (from < 0 || to < 0) {
        rebuild();
        return;
    }
    Node *moving = m_roots[from].get();
    const int first = rowOf(moving);
    const int last = first + visibleCount(moving);
    const int target = rowOf(m_roots[to].get());
    if (first < 0 || target < 0 || !beginMoveRows(QModelIndex(), first, last, QModelIndex(), target)) {
        rebuild();
        return;
    }
    auto taken = std::move(m_roots[from]);
    m_roots.erase(m_roots.begin() + from);
    m_roots.insert(m_roots.begin() + (to > from ? to - 1 : to), std::move(taken));
    renumberPlaces();
    m_rows.clear();
    for (const auto &root : m_roots) {
        flatten(root.get(), m_rows);
    }
    endMoveRows();
    bump();
}

int FolderTree::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_rows.size());
}

QHash<int, QByteArray> FolderTree::roleNames() const
{
    return {
        {NameRole, "name"},
        {IconRole, "iconName"},
        {UrlRole, "url"},
        {KindRole, "kind"},
        {UdiRole, "udi"},
        {RemovableRole, "removable"},
        {DepthRole, "depth"},
        {ExpandableRole, "expandable"},
        {ExpandedRole, "expanded"},
        {PlaceRole, "placeRow"},
    };
}

QVariant FolderTree::data(const QModelIndex &index, int role) const
{
    const Node *node = nodeAt(index.row());
    if (!index.isValid() || !node) {
        return {};
    }
    switch (role) {
    case NameRole:
        return node->name;
    case IconRole:
        return node->icon;
    case UrlRole:
        return node->url;
    case KindRole:
        return node->kind;
    case UdiRole:
        return node->udi;
    case RemovableRole:
        return node->removable;
    case DepthRole:
        return node->depth;
    case ExpandableRole:
        return expandable(node);
    case ExpandedRole:
        return node->expanded && expandable(node);
    case PlaceRole:
        return node->place;
    }
    return {};
}

QVariantMap FolderTree::get(int row) const
{
    const Node *node = nodeAt(row);
    if (!node) {
        return {};
    }
    return {
        {QStringLiteral("index"), row},
        {QStringLiteral("name"), node->name},
        {QStringLiteral("iconName"), node->icon},
        {QStringLiteral("url"), node->url},
        {QStringLiteral("kind"), node->kind},
        {QStringLiteral("udi"), node->udi},
        {QStringLiteral("removable"), node->removable},
        {QStringLiteral("depth"), node->depth},
        {QStringLiteral("expandable"), expandable(node)},
        {QStringLiteral("expanded"), node->expanded && expandable(node)},
        {QStringLiteral("placeRow"), node->place},
    };
}

int FolderTree::rowFor(const QUrl &url) const
{
    if (url.scheme() == QLatin1String("trash")) {
        for (int i = 0; i < m_rows.size(); ++i) {
            if (m_rows.at(i)->kind == QLatin1String("bin")) {
                return i;
            }
        }
        return -1;
    }
    if (url.isEmpty()) {
        return -1;
    }
    // A folder that shows in several places lights up where Expand to
    // open folder went, else as a place of its own, else wherever it is.
    int top = -1;
    int any = -1;
    for (int i = 0; i < m_rows.size(); ++i) {
        const Node *node = m_rows.at(i);
        if (node->url.isEmpty() || !sameUrl(node->url, url)) {
            continue;
        }
        if (!m_revealedKey.isEmpty() && node->key == m_revealedKey) {
            return i;
        }
        if (top < 0 && node->depth == 0) {
            top = i;
        }
        if (any < 0) {
            any = i;
        }
    }
    return top >= 0 ? top : any;
}

int FolderTree::placeAt(int row) const
{
    const Node *node = nodeAt(row);
    return node ? node->place : -1;
}

int FolderTree::rowForPlace(int place) const
{
    if (place < 0) {
        return -1;
    }
    for (int i = 0; i < m_rows.size(); ++i) {
        if (m_rows.at(i)->place == place) {
            return i;
        }
    }
    return -1;
}

int FolderTree::parentRow(int row) const
{
    const Node *node = nodeAt(row);
    return node && node->parent ? rowOf(node->parent) : -1;
}

void FolderTree::expand(int row)
{
    Node *node = nodeAt(row);
    if (!node || node->expanded || !expandable(node)) {
        return;
    }
    expandedKeys().insert(node->key);
    setExpanded(node, true);
    bump();
}

void FolderTree::collapse(int row)
{
    Node *node = nodeAt(row);
    if (!node || !node->expanded) {
        return;
    }
    expandedKeys().remove(node->key);
    setExpanded(node, false);
    bump();
}

void FolderTree::toggle(int row)
{
    const Node *node = nodeAt(row);
    if (node && node->expanded && expandable(node)) {
        collapse(row);
    } else {
        expand(row);
    }
}

void FolderTree::flatten(Node *node, QList<Node *> &rows) const
{
    rows.append(node);
    if (node->expanded) {
        for (const auto &child : node->children) {
            flatten(child.get(), rows);
        }
    }
}

int FolderTree::visibleCount(const Node *node) const
{
    if (!node->expanded) {
        return 0;
    }
    int count = 0;
    for (const auto &child : node->children) {
        count += 1 + visibleCount(child.get());
    }
    return count;
}

bool FolderTree::isVisible(const Node *node) const
{
    for (const Node *up = node->parent; up; up = up->parent) {
        if (!up->expanded) {
            return false;
        }
    }
    return true;
}

bool FolderTree::expandable(const Node *node) const
{
    if (node->fixed > 0 || node->kind == QLatin1String("computer")) {
        return node->subfolders != Subfolders::No;
    }
    return node->listable && node->subfolders != Subfolders::No;
}

int FolderTree::rowOf(const Node *node) const
{
    return int(m_rows.indexOf(const_cast<Node *>(node)));
}

FolderTree::Node *FolderTree::nodeAt(int row) const
{
    return row >= 0 && row < m_rows.size() ? m_rows.at(row) : nullptr;
}

void FolderTree::changed(Node *node, const QList<int> &roles)
{
    if (m_quiet) {
        return;
    }
    const int row = rowOf(node);
    if (row >= 0) {
        Q_EMIT dataChanged(index(row), index(row), roles);
    }
}

void FolderTree::bump()
{
    ++m_revision;
    Q_EMIT revisionChanged();
}

void FolderTree::setExpanded(Node *node, bool on)
{
    if (on == node->expanded) {
        return;
    }
    const bool shown = !m_quiet && isVisible(node);
    const int row = shown ? rowOf(node) : -1;
    if (on) {
        // The places that come with it show at once, closed; listed
        // folders arrive as the listing does.
        if (shown && !node->children.empty()) {
            beginInsertRows(QModelIndex(), row + 1, row + int(node->children.size()));
            node->expanded = true;
            for (size_t i = 0; i < node->children.size(); ++i) {
                m_rows.insert(row + 1 + int(i), node->children[i].get());
            }
            endInsertRows();
        } else {
            node->expanded = true;
        }
        changed(node, {ExpandedRole});
        startListening(node);
        for (int i = 0; i < node->fixed && i < int(node->children.size()); ++i) {
            applyExpansion(node->children[i].get());
        }
        return;
    }
    const int count = shown ? visibleCount(node) : 0;
    if (count > 0) {
        beginRemoveRows(QModelIndex(), row + 1, row + count);
    }
    unload(node);
    node->expanded = false;
    if (count > 0) {
        m_rows.remove(row + 1, count);
        endRemoveRows();
    }
    changed(node, {ExpandedRole, ExpandableRole});
}

// Closing a folder lets go of everything listed under it; what was open
// inside is remembered and opens again with it.
void FolderTree::unload(Node *node)
{
    stopListening(node);
    for (int i = int(node->children.size()) - 1; i >= node->fixed; --i) {
        release(node->children[i].get());
    }
    node->children.erase(node->children.begin() + std::min<size_t>(node->fixed, node->children.size()), node->children.end());
    for (int i = 0; i < node->fixed && i < int(node->children.size()); ++i) {
        Node *child = node->children[i].get();
        unload(child);
        child->expanded = false;
    }
    if (node->kind != QLatin1String("computer")) {
        node->listed = false;
    }
}

void FolderTree::release(Node *node)
{
    stopListening(node);
    for (const auto &child : node->children) {
        release(child.get());
    }
}

void FolderTree::release(const QUrl &url)
{
    if (!m_complete.contains(url)) {
        m_lister->stop(url);
    }
    m_lister->forgetDirs(url);
    m_open.remove(url);
    m_complete.remove(url);
}

void FolderTree::startListening(Node *node)
{
    if (!node->listable || node->listening) {
        return;
    }
    node->listening = true;
    const QUrl url = clean(node->url);
    const bool held = m_open.contains(url);
    m_listening.insert(url, node);
    if (!held) {
        m_open.insert(url);
        m_lister->openUrl(url, KCoreDirLister::Keep);
        return;
    }
    // Already listed for another row, or for the tree this one replaced.
    const KFileItemList items = m_lister->itemsForDir(url);
    for (const KFileItem &item : items) {
        insertFolder(node, item);
    }
    if (m_complete.contains(url)) {
        node->listed = true;
        settle(node);
    }
}

void FolderTree::stopListening(Node *node)
{
    if (!node->listening) {
        return;
    }
    node->listening = false;
    const QUrl url = clean(node->url);
    m_listening.remove(url, node);
    if (!m_listening.contains(url)) {
        release(url);
    }
}

FolderTree::Sort FolderTree::sortFor(const Node *parent) const
{
    Sort sort;
    if (parent->url.isValid() && !parent->url.isEmpty()) {
        int column = 0;
        Settings::instance()->sortFor(parent->url, &column, &sort.descending);
        sort.byDate = column == 1;
    }
    return sort;
}

bool FolderTree::lessThan(const Sort &sort, const Node *a, const Node *b) const
{
    int c = 0;
    if (sort.byDate) {
        c = a->modified < b->modified ? -1 : a->modified > b->modified ? 1 : 0;
    }
    if (c == 0) {
        c = m_collator.compare(a->name, b->name);
    }
    return sort.descending ? c > 0 : c < 0;
}

void FolderTree::insertFolder(Node *parent, const KFileItem &item)
{
    if (!item.isDir() || isSystemFolder(item.name())) {
        return;
    }
    const QUrl url = clean(item.url());
    for (size_t i = parent->fixed; i < parent->children.size(); ++i) {
        if (sameUrl(parent->children[i]->url, url)) {
            return;
        }
    }
    auto node = fixedNode(item.text(), folderIcon(url), url, QStringLiteral("folder"), parent);
    node->fromListing = true;
    const QDateTime modified = item.time(KFileItem::ModificationTime);
    node->modified = modified.isValid() ? modified.toSecsSinceEpoch() : 0;
    const auto known = m_hasSubfolders.constFind(url);
    if (known != m_hasSubfolders.cend()) {
        node->subfolders = *known ? Subfolders::Yes : Subfolders::No;
    }

    const Sort sort = sortFor(parent);
    auto at = std::lower_bound(parent->children.begin() + parent->fixed, parent->children.end(), node, [this, &sort](const auto &a, const auto &b) {
        return lessThan(sort, a.get(), b.get());
    });
    Node *added = node.get();
    const bool shown = !m_quiet && parent->expanded && isVisible(parent);
    if (shown) {
        int row = rowOf(parent) + 1;
        for (auto it = parent->children.begin(); it != at; ++it) {
            row += 1 + visibleCount(it->get());
        }
        beginInsertRows(QModelIndex(), row, row);
        parent->children.insert(at, std::move(node));
        m_rows.insert(row, added);
        endInsertRows();
    } else {
        parent->children.insert(at, std::move(node));
    }
    if (parent->subfolders != Subfolders::Yes) {
        parent->subfolders = Subfolders::Yes;
        changed(parent, {ExpandableRole});
    }
    if (added->subfolders == Subfolders::Unknown) {
        queueCheck(url);
    }
    applyExpansion(added);
}

void FolderTree::removeChild(Node *parent, int index)
{
    Node *child = parent->children[index].get();
    const bool shown = !m_quiet && parent->expanded && isVisible(parent);
    const int row = shown ? rowOf(child) : -1;
    const int count = row >= 0 ? 1 + visibleCount(child) : 0;
    if (count > 0) {
        beginRemoveRows(QModelIndex(), row, row + count - 1);
    }
    release(child);
    parent->children.erase(parent->children.begin() + index);
    if (count > 0) {
        m_rows.remove(row, count);
        endRemoveRows();
    }
    if (parent->listed) {
        settle(parent);
    }
}

// Once a folder is listed, its chevron shows only if it has folders.
void FolderTree::settle(Node *node)
{
    const bool any = int(node->children.size()) > node->fixed || node->fixed > 0;
    const Subfolders now = any ? Subfolders::Yes : Subfolders::No;
    if (node->url.isLocalFile() && node->fixed == 0) {
        m_hasSubfolders.insert(clean(node->url), any);
    }
    // An open folder left empty stays open, chevron gone, so a folder
    // put back in it (a rename arrives as a removal and an addition)
    // shows where it was.
    if (now != node->subfolders) {
        node->subfolders = now;
        changed(node, {ExpandableRole, ExpandedRole});
    }
}

void FolderTree::queueCheck(const QUrl &url)
{
    if (!url.isLocalFile() || m_hasSubfolders.contains(clean(url))) {
        return;
    }
    m_toCheck.insert(clean(url));
    if (!m_checkTimer.isActive()) {
        m_checkTimer.start();
    }
}

// Whether each folder has a folder inside, read on a worker thread: the
// first folder found ends the look, so a big folder of files is the only
// slow case, and it never holds up the window.
void FolderTree::runChecks()
{
    const QList<QUrl> urls(m_toCheck.cbegin(), m_toCheck.cend());
    m_toCheck.clear();
    if (urls.isEmpty()) {
        return;
    }
    const bool hidden = Settings::instance()->showHidden();
    QPointer<FolderTree> self(this);
    (void)QtConcurrent::run([self, urls, hidden] {
        QHash<QUrl, bool> found;
        for (const QUrl &url : urls) {
            if (!self) {
                return;
            }
            QDir::Filters filters = QDir::Dirs | QDir::NoDotAndDotDot;
            if (hidden) {
                filters |= QDir::Hidden;
            }
            QDirIterator it(url.toLocalFile(), filters);
            found.insert(url, it.hasNext());
        }
        QMetaObject::invokeMethod(qApp, [self, found, hidden] {
            if (self && Settings::instance()->showHidden() == hidden) {
                self->applySubfolders(found);
            }
        });
    });
}

void FolderTree::applySubfolders(const QHash<QUrl, bool> &found)
{
    for (auto it = found.cbegin(); it != found.cend(); ++it) {
        m_hasSubfolders.insert(it.key(), it.value());
    }
    forEach([this, &found](Node *node) {
        if (node->listed || node->fixed > 0 || !node->url.isLocalFile()) {
            return;
        }
        const auto it = found.constFind(clean(node->url));
        if (it == found.cend()) {
            return;
        }
        const Subfolders now = *it ? Subfolders::Yes : Subfolders::No;
        if (now != node->subfolders) {
            node->subfolders = now;
            changed(node, {ExpandableRole});
        }
    });
}

void FolderTree::onItemsAdded(const QUrl &dir, const KFileItemList &items)
{
    const QList<Node *> nodes = m_listening.values(clean(dir));
    for (Node *node : nodes) {
        for (const KFileItem &item : items) {
            insertFolder(node, item);
        }
    }
    if (!nodes.isEmpty()) {
        bump();
        continueReveal();
    }
}

void FolderTree::onItemsDeleted(const KFileItemList &items)
{
    bool any = false;
    for (const KFileItem &item : items) {
        const QUrl url = clean(item.url());
        const QList<Node *> parents = m_listening.values(clean(KIO::upUrl(url)));
        for (Node *parent : parents) {
            for (int i = parent->fixed; i < int(parent->children.size()); ++i) {
                if (sameUrl(parent->children[i]->url, url)) {
                    removeChild(parent, i);
                    any = true;
                    break;
                }
            }
        }
        m_hasSubfolders.remove(url);
    }
    if (any) {
        bump();
    }
}

void FolderTree::onRefreshItems(const QList<QPair<KFileItem, KFileItem>> &items)
{
    bool any = false;
    for (const auto &[before, after] : items) {
        const QUrl from = clean(before.url());
        const QUrl to = clean(after.url());
        const QList<Node *> parents = m_listening.values(clean(KIO::upUrl(from)));
        for (Node *parent : parents) {
            for (int i = parent->fixed; i < int(parent->children.size()); ++i) {
                Node *child = parent->children[i].get();
                if (!sameUrl(child->url, from)) {
                    continue;
                }
                const QDateTime modified = after.time(KFileItem::ModificationTime);
                const qint64 stamp = modified.isValid() ? modified.toSecsSinceEpoch() : 0;
                if (from == to && child->name == after.text() && (stamp == child->modified || !sortFor(parent).byDate)) {
                    child->modified = stamp;
                    // Its own contents changed: a folder made or removed
                    // inside may change its chevron.
                    if (!child->listed) {
                        m_hasSubfolders.remove(to);
                        queueCheck(to);
                    }
                    break;
                }
                // Renamed or moved along: it goes where its new name sorts.
                removeChild(parent, i);
                insertFolder(parent, after);
                any = true;
                break;
            }
        }
        if (from != to) {
            m_hasSubfolders.remove(from);
        }
    }
    if (any) {
        bump();
    }
}

void FolderTree::onCompleted(const QUrl &dir)
{
    const QUrl url = clean(dir);
    if (!m_open.contains(url)) {
        return;
    }
    m_complete.insert(url);
    const QList<Node *> nodes = m_listening.values(url);
    for (Node *node : nodes) {
        node->listed = true;
        settle(node);
    }
    continueReveal();
}

void FolderTree::onClearDir(const QUrl &dir)
{
    const QUrl url = clean(dir);
    m_complete.remove(url);
    const QList<Node *> nodes = m_listening.values(url);
    for (Node *node : nodes) {
        node->listed = false;
        for (int i = int(node->children.size()) - 1; i >= node->fixed; --i) {
            removeChild(node, i);
        }
    }
    if (!nodes.isEmpty()) {
        bump();
    }
}

void FolderTree::onJobError(KIO::Job *job)
{
    // A folder that cannot be read counts as listed with nothing in it.
    if (auto simple = qobject_cast<KIO::SimpleJob *>(job)) {
        onCompleted(simple->url());
    }
}

void FolderTree::reveal(const QUrl &url)
{
    m_reveal = url.isEmpty() ? QUrl() : clean(url);
    continueReveal();
}

void FolderTree::continueReveal()
{
    if (m_reveal.isEmpty()) {
        return;
    }
    const QUrl target = m_reveal;
    // The place the folder is deepest inside; This computer covers
    // whatever no place does.
    Node *best = nullptr;
    int bestLength = -2;
    forEach([&](Node *node) {
        if (node->fromListing) {
            return;
        }
        int length = -2;
        if (node->kind == QLatin1String("computer") && target.isLocalFile()) {
            length = -1;
        } else if (!node->url.isEmpty() && coversUrl(node->url, target)) {
            length = int(clean(node->url).path().size());
        }
        if (length > bestLength || (length == bestLength && best && node->depth < best->depth)) {
            best = node;
            bestLength = length;
        }
    });
    if (!best) {
        m_reveal.clear();
        return;
    }
    // Opens the way down to where it starts.
    QList<Node *> above;
    for (Node *up = best->parent; up; up = up->parent) {
        above.prepend(up);
    }
    for (Node *up : std::as_const(above)) {
        if (!up->expanded) {
            expandedKeys().insert(up->key);
            setExpanded(up, true);
        }
    }
    Node *node = best;
    while (true) {
        if (!node->url.isEmpty() && sameUrl(node->url, target)) {
            m_reveal.clear();
            m_revealedKey = node->key;
            bump();
            Q_EMIT revealed(rowOf(node));
            return;
        }
        if (!node->expanded && expandable(node)) {
            expandedKeys().insert(node->key);
            setExpanded(node, true);
            bump();
        }
        Node *next = nullptr;
        for (const auto &child : node->children) {
            if (!child->url.isEmpty() && coversUrl(child->url, target)) {
                if (!next || clean(child->url).path().size() > clean(next->url).path().size()) {
                    next = child.get();
                }
            }
        }
        if (next) {
            node = next;
            continue;
        }
        if (node->listed || !node->listable || !node->expanded) {
            // Not in the tree (a hidden folder with hidden items off): the
            // nearest folder that is lights up instead.
            m_reveal.clear();
            m_revealedKey = node->key;
            bump();
            Q_EMIT revealed(rowOf(node));
            return;
        }
        return;
    }
}

void FolderTree::resort(const QUrl &url)
{
    forEach([this, &url](Node *node) {
        if (!node->expanded || !sameUrl(node->url, url) || int(node->children.size()) <= node->fixed + 1) {
            return;
        }
        const Sort sort = sortFor(node);
        std::vector<Node *> order;
        for (size_t i = node->fixed; i < node->children.size(); ++i) {
            order.push_back(node->children[i].get());
        }
        auto sorted = order;
        std::stable_sort(sorted.begin(), sorted.end(), [this, &sort](const Node *a, const Node *b) {
            return lessThan(sort, a, b);
        });
        if (sorted == order) {
            return;
        }
        const bool shown = isVisible(node);
        const int row = shown ? rowOf(node) : -1;
        const int count = row >= 0 ? visibleCount(node) : 0;
        if (count > 0) {
            beginRemoveRows(QModelIndex(), row + 1, row + count);
            m_rows.remove(row + 1, count);
            endRemoveRows();
        }
        std::stable_sort(node->children.begin() + node->fixed, node->children.end(), [this, &sort](const auto &a, const auto &b) {
            return lessThan(sort, a.get(), b.get());
        });
        if (count > 0) {
            QList<Node *> rows;
            for (const auto &child : node->children) {
                flatten(child.get(), rows);
            }
            beginInsertRows(QModelIndex(), row + 1, row + int(rows.size()));
            for (int i = 0; i < rows.size(); ++i) {
                m_rows.insert(row + 1 + i, rows.at(i));
            }
            endInsertRows();
        }
    });
    bump();
}
