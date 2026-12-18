#include "settings.h"

#include <KConfigGroup>
#include <KDirWatch>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QScreen>
#include <QSize>
#include <QStandardPaths>

#include <algorithm>

namespace
{
QString configPath(const QString &name)
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QLatin1Char('/') + name;
}
}

Settings *Settings::instance()
{
    static Settings *settings = new Settings;
    return settings;
}

Settings *Settings::create(QQmlEngine *, QJSEngine *)
{
    auto settings = instance();
    QJSEngine::setObjectOwnership(settings, QJSEngine::CppOwnership);
    return settings;
}

Settings::Settings(QObject *parent)
    : QObject(parent)
    , m_config(KSharedConfig::openConfig(QStringLiteral("wildosfilesrc")))
{
    const KConfigGroup group(m_config, QStringLiteral("View"));
    m_showExtensions = group.readEntry("ShowExtensions", false);
    m_showHidden = group.readEntry("ShowHidden", false);
    m_detailsPane = group.readEntry("DetailsPane", false);
    m_previewPane = !m_detailsPane && group.readEntry("PreviewPane", false);
    m_paneWidth = std::clamp(group.readEntry("PaneWidth", 264), 200, 900);
    m_compactView = group.readEntry("CompactView", false);
    m_navigationPane = group.readEntry("NavigationPane", true);
    m_statusBar = group.readEntry("StatusBar", true);
    const KConfigGroup widths(m_config, QStringLiteral("ColumnWidths"));
    const QStringList keys = widths.keyList();
    for (const QString &key : keys) {
        const int width = widths.readEntry(key, 0);
        if (width > 0) {
            m_columnWidths.insert(key, std::clamp(width, 20, 4000));
        }
    }
    m_sidebarWidth = std::clamp(group.readEntry("SidebarWidth", 196), 140, 420);
    m_restoreTabs = group.readEntry("RestoreTabs", false);
    m_itemCheckBoxes = group.readEntry("ItemCheckBoxes", false);

    readClickMode();
    // Watched as files: KDE's own settings pages write SingleClick without
    // KConfig's change notice.
    KDirWatch::self()->addFile(configPath(QStringLiteral("kdeglobals")));
    KDirWatch::self()->addFile(configPath(QStringLiteral("wildosfilesrc")));
    const auto changed = [this](const QString &path) {
        if (path == configPath(QStringLiteral("kdeglobals")) || path == configPath(QStringLiteral("wildosfilesrc"))) {
            readClickMode();
        }
    };
    connect(KDirWatch::self(), &KDirWatch::dirty, this, changed);
    connect(KDirWatch::self(), &KDirWatch::created, this, changed);
}

// Read from fresh copies of both files, so the shared config this class
// writes through is never reparsed under it.
void Settings::readClickMode()
{
    const KConfig globals(QStringLiteral("kdeglobals"), KConfig::NoGlobals);
    const bool single = KConfigGroup(&globals, QStringLiteral("KDE")).readEntry("SingleClick", false);
    const KConfig files(QStringLiteral("wildosfilesrc"), KConfig::SimpleConfig);
    const QString underline = KConfigGroup(&files, QStringLiteral("View")).readEntry("UnderlineTitles", QStringLiteral("hover")) == QLatin1String("always")
        ? QStringLiteral("always") : QStringLiteral("hover");
    if (single != m_singleClick || underline != m_underlineTitles) {
        m_singleClick = single;
        m_underlineTitles = underline;
        Q_EMIT clickModeChanged();
    }
}

void Settings::setSingleClick(bool on)
{
    if (on == m_singleClick) {
        return;
    }
    m_singleClick = on;
    KSharedConfigPtr globals = KSharedConfig::openConfig(QStringLiteral("kdeglobals"), KConfig::NoGlobals);
    globals->reparseConfiguration();
    KConfigGroup(globals, QStringLiteral("KDE")).writeEntry("SingleClick", on, KConfig::Notify);
    globals->sync();
    // What KDE's own page sends (SettingsChanged, SETTINGS_MOUSE): running
    // Qt apps reread SingleClick, so their file dialogs follow at once.
    auto message = QDBusMessage::createSignal(QStringLiteral("/KGlobalSettings"), QStringLiteral("org.kde.KGlobalSettings"), QStringLiteral("notifyChange"));
    message << 3 << 0;
    QDBusConnection::sessionBus().send(message);
    Q_EMIT clickModeChanged();
}

void Settings::setUnderlineTitles(const QString &when)
{
    const QString value = when == QLatin1String("always") ? QStringLiteral("always") : QStringLiteral("hover");
    if (value != m_underlineTitles) {
        m_underlineTitles = value;
        write("UnderlineTitles", value);
        Q_EMIT clickModeChanged();
    }
}

void Settings::setItemCheckBoxes(bool on)
{
    if (on != m_itemCheckBoxes) {
        m_itemCheckBoxes = on;
        write("ItemCheckBoxes", on);
        Q_EMIT itemCheckBoxesChanged();
    }
}

void Settings::setRestoreTabs(bool on)
{
    if (on == m_restoreTabs) {
        return;
    }
    m_restoreTabs = on;
    write("RestoreTabs", on);
    if (!on) {
        // Nothing is kept about the last window once this is off.
        m_config->deleteGroup(QStringLiteral("Session"));
        m_config->sync();
    }
    Q_EMIT restoreTabsChanged();
}

QList<QUrl> Settings::takeSavedTabs()
{
    if (!m_restoreTabs || m_tabsTaken) {
        return {};
    }
    m_tabsTaken = true;
    const KConfigGroup group(m_config, QStringLiteral("Session"));
    const QStringList saved = group.readEntry("Tabs", QStringList());
    QList<QUrl> urls;
    for (const QString &address : saved) {
        const QUrl url(address);
        // A folder deleted since would only open as an error.
        if (url.isValid() && (!url.isLocalFile() || QFileInfo(url.toLocalFile()).isDir())) {
            urls.append(url);
        }
    }
    return urls;
}

int Settings::savedTab() const
{
    const KConfigGroup group(m_config, QStringLiteral("Session"));
    return group.readEntry("CurrentTab", 0);
}

void Settings::saveTabs(const QList<QUrl> &urls, int current)
{
    if (!m_restoreTabs) {
        return;
    }
    QStringList addresses;
    for (const QUrl &url : urls) {
        addresses.append(url.toString());
    }
    KConfigGroup group(m_config, QStringLiteral("Session"));
    group.writeEntry("Tabs", addresses);
    group.writeEntry("CurrentTab", current);
    m_config->sync();
}

void Settings::setSidebarWidth(int width)
{
    width = std::clamp(width, 140, 420);
    if (width != m_sidebarWidth) {
        m_sidebarWidth = width;
        write("SidebarWidth", width);
        Q_EMIT sidebarWidthChanged();
    }
}

QStringList Settings::pinnedPlaces() const
{
    const KConfigGroup group(m_config, QStringLiteral("Sidebar"));
    return group.readEntry("Pinned", QStringList());
}

void Settings::setPinnedPlaces(const QStringList &places)
{
    KConfigGroup group(m_config, QStringLiteral("Sidebar"));
    group.writeEntry("Pinned", places);
    m_config->sync();
}

void Settings::write(const char *key, const QVariant &value)
{
    KConfigGroup group(m_config, QStringLiteral("View"));
    group.writeEntry(key, value);
    m_config->sync();
}

void Settings::setShowExtensions(bool on)
{
    if (on != m_showExtensions) {
        m_showExtensions = on;
        write("ShowExtensions", on);
        Q_EMIT showExtensionsChanged();
    }
}

void Settings::setShowHidden(bool on)
{
    if (on != m_showHidden) {
        m_showHidden = on;
        write("ShowHidden", on);
        Q_EMIT showHiddenChanged();
    }
}

void Settings::setDetailsPane(bool on)
{
    if (on != m_detailsPane) {
        m_detailsPane = on;
        write("DetailsPane", on);
        Q_EMIT detailsPaneChanged();
        if (on) {
            setPreviewPane(false);
        }
    }
}

void Settings::setPreviewPane(bool on)
{
    if (on != m_previewPane) {
        m_previewPane = on;
        write("PreviewPane", on);
        Q_EMIT previewPaneChanged();
        if (on) {
            setDetailsPane(false);
        }
    }
}

void Settings::setCompactView(bool on)
{
    if (on != m_compactView) {
        m_compactView = on;
        write("CompactView", on);
        Q_EMIT compactViewChanged();
    }
}

void Settings::setNavigationPane(bool on)
{
    if (on != m_navigationPane) {
        m_navigationPane = on;
        write("NavigationPane", on);
        Q_EMIT navigationPaneChanged();
    }
}

void Settings::setStatusBar(bool on)
{
    if (on != m_statusBar) {
        m_statusBar = on;
        write("StatusBar", on);
        Q_EMIT statusBarChanged();
    }
}

void Settings::setPaneWidth(int width)
{
    width = std::clamp(width, 200, 900);
    if (width != m_paneWidth) {
        m_paneWidth = width;
        write("PaneWidth", width);
        Q_EMIT paneWidthChanged();
    }
}

void Settings::setColumnWidths(const QVariantMap &widths)
{
    QVariantMap clean;
    for (auto it = widths.cbegin(); it != widths.cend(); ++it) {
        const int width = qRound(it.value().toDouble());
        if (!it.key().isEmpty() && width > 0) {
            clean.insert(it.key(), std::clamp(width, 20, 4000));
        }
    }
    if (clean == m_columnWidths) {
        return;
    }
    m_columnWidths = clean;
    m_config->deleteGroup(QStringLiteral("ColumnWidths"));
    KConfigGroup group(m_config, QStringLiteral("ColumnWidths"));
    for (auto it = clean.cbegin(); it != clean.cend(); ++it) {
        group.writeEntry(it.key(), it.value().toInt());
    }
    // Shares of the width, from before the columns had widths of their own.
    KConfigGroup(m_config, QStringLiteral("View")).deleteEntry("ColumnWeights");
    m_config->sync();
    Q_EMIT columnWidthsChanged();
}

namespace
{
const QStringList templateKinds{QStringLiteral("general"), QStringLiteral("documents"), QStringLiteral("pictures"), QStringLiteral("music"), QStringLiteral("videos")};

bool inside(const QString &path, QStandardPaths::StandardLocation location)
{
    const QString place = QStandardPaths::writableLocation(location);
    return !place.isEmpty() && place != QDir::homePath() && (path == place || path.startsWith(place + QLatin1Char('/')));
}
}

QString Settings::folderTemplate(const QUrl &url) const
{
    if (!url.isLocalFile()) {
        return QStringLiteral("general");
    }
    const QString path = QDir::cleanPath(url.toLocalFile());
    const KConfigGroup group(m_config, QStringLiteral("FolderTemplates"));
    // The folder's own choice, or the nearest folder above it chosen for
    // its subfolders too.
    QString at = path;
    bool own = true;
    while (!at.isEmpty()) {
        const QStringList saved = group.readEntry(QUrl::fromLocalFile(at).toString(QUrl::StripTrailingSlash), QString()).split(QLatin1Char(','));
        if (templateKinds.contains(saved.value(0)) && (own || saved.value(1) == QLatin1String("sub"))) {
            return saved.value(0);
        }
        if (at == QStringLiteral("/")) {
            break;
        }
        at = QFileInfo(at).path();
        own = false;
    }
    if (inside(path, QStandardPaths::PicturesLocation)) {
        return QStringLiteral("pictures");
    }
    if (inside(path, QStandardPaths::MoviesLocation)) {
        return QStringLiteral("videos");
    }
    if (inside(path, QStandardPaths::MusicLocation)) {
        return QStringLiteral("music");
    }
    if (inside(path, QStandardPaths::DocumentsLocation)) {
        return QStringLiteral("documents");
    }
    return QStringLiteral("general");
}

bool Settings::folderTemplateForSubfolders(const QUrl &url) const
{
    const KConfigGroup group(m_config, QStringLiteral("FolderTemplates"));
    return group.readEntry(url.toString(QUrl::StripTrailingSlash), QString()).section(QLatin1Char(','), 1, 1) == QLatin1String("sub");
}

void Settings::setFolderTemplate(const QUrl &url, const QString &kind, bool subfolders)
{
    if (!url.isLocalFile() || !templateKinds.contains(kind)) {
        return;
    }
    const QString key = url.toString(QUrl::StripTrailingSlash);
    KConfigGroup group(m_config, QStringLiteral("FolderTemplates"));
    group.writeEntry(key, subfolders ? kind + QStringLiteral(",sub") : kind);
    // The folder opens with its new template's view, as on Windows, so a
    // view it remembered from before goes, and so do its subfolders' when
    // they take it too.
    KConfigGroup views(m_config, QStringLiteral("FolderViews"));
    const QStringList keys = views.keyList();
    for (const QString &k : keys) {
        if (k == key || (subfolders && k.startsWith(key + QLatin1Char('/')))) {
            views.deleteEntry(k);
        }
    }
    m_config->sync();
    Q_EMIT viewsChanged();
}

// The two kinds of folder Files gives a default view: photos and videos,
// and everything else.
bool Settings::mediaFolder(const QUrl &url) const
{
    const QString kind = folderTemplate(url);
    return kind == QLatin1String("pictures") || kind == QLatin1String("videos");
}

QString Settings::viewFor(const QUrl &url) const
{
    // This computer lists its drives as tiles with a space bar, as on
    // Windows.
    if (url.scheme() == QLatin1String("wildos")) {
        return QStringLiteral("tiles");
    }
    // Photo and video folders open with large icons, as they do on
    // Windows; everything else starts in the design's medium icons, until
    // View > Apply to all folders picks another.
    const KConfigGroup defaults(m_config, QStringLiteral("FolderViewDefaults"));
    const QString fallback = mediaFolder(url) ? defaults.readEntry("Media", QStringLiteral("large")) : defaults.readEntry("General", QStringLiteral("icons"));
    const KConfigGroup group(m_config, QStringLiteral("FolderViews"));
    return group.readEntry(url.toString(QUrl::StripTrailingSlash), fallback);
}

void Settings::applyViewToAll(const QUrl &url, const QString &mode)
{
    if (url.scheme() == QLatin1String("wildos")) {
        return;
    }
    // Every folder of the same kind takes this view, including those that
    // remembered one of their own, as Windows' Apply to Folders does.
    const bool media = mediaFolder(url);
    KConfigGroup defaults(m_config, QStringLiteral("FolderViewDefaults"));
    defaults.writeEntry(media ? "Media" : "General", mode);
    KConfigGroup group(m_config, QStringLiteral("FolderViews"));
    const QStringList keys = group.keyList();
    for (const QString &key : keys) {
        const QUrl folder(key);
        if (folder.scheme() != QLatin1String("wildos") && mediaFolder(folder) == media) {
            group.deleteEntry(key);
        }
    }
    m_config->sync();
    Q_EMIT viewsChanged();
}

void Settings::resetViews()
{
    m_config->deleteGroup(QStringLiteral("FolderViewDefaults"));
    m_config->deleteGroup(QStringLiteral("FolderViews"));
    m_config->sync();
    Q_EMIT viewsChanged();
}

void Settings::sortFor(const QUrl &url, int *column, bool *descending) const
{
    *column = 0;
    *descending = false;
    const KConfigGroup group(m_config, QStringLiteral("FolderSorts"));
    const QStringList saved = group.readEntry(url.toString(QUrl::StripTrailingSlash), QString()).split(QLatin1Char(','));
    if (saved.size() == 2) {
        // Four fixed columns and up to four added ones.
        *column = std::clamp(saved.at(0).toInt(), 0, 7);
        *descending = saved.at(1) == QLatin1String("1");
    }
}

void Settings::setSortFor(const QUrl &url, int column, bool descending)
{
    KConfigGroup group(m_config, QStringLiteral("FolderSorts"));
    const QString key = url.toString(QUrl::StripTrailingSlash);
    if (column == 0 && !descending) {
        group.deleteEntry(key);
    } else {
        group.writeEntry(key, QStringLiteral("%1,%2").arg(column).arg(descending ? 1 : 0));
    }
    m_config->sync();
}

QSize Settings::windowSize() const
{
    const KConfigGroup group(m_config, QStringLiteral("Window"));
    QSize size = group.readEntry("Size", QSize(980, 620));
    // A size saved on a large monitor would hang off a laptop's screen.
    if (const QScreen *screen = QGuiApplication::primaryScreen()) {
        size = size.boundedTo(screen->availableSize());
    }
    return size;
}

bool Settings::windowMaximised() const
{
    const KConfigGroup group(m_config, QStringLiteral("Window"));
    return group.readEntry("Maximised", false);
}

void Settings::setWindowMaximised(bool on)
{
    KConfigGroup group(m_config, QStringLiteral("Window"));
    group.writeEntry("Maximised", on);
    m_config->sync();
}

void Settings::setWindowSize(const QSize &size)
{
    KConfigGroup group(m_config, QStringLiteral("Window"));
    group.writeEntry("Size", size);
    m_config->sync();
}

void Settings::setViewFor(const QUrl &url, const QString &mode)
{
    KConfigGroup group(m_config, QStringLiteral("FolderViews"));
    group.writeEntry(url.toString(QUrl::StripTrailingSlash), mode);
    m_config->sync();
    Q_EMIT viewsChanged();
}

void Settings::groupFor(const QUrl &url, int *by, bool *descending) const
{
    *by = 0;
    *descending = false;
    const KConfigGroup group(m_config, QStringLiteral("FolderGroups"));
    const QStringList saved = group.readEntry(url.toString(QUrl::StripTrailingSlash), QString()).split(QLatin1Char(','));
    if (saved.size() == 2) {
        *by = std::clamp(saved.at(0).toInt(), 0, 6);
        *descending = saved.at(1) == QLatin1String("1");
    }
}

void Settings::setGroupFor(const QUrl &url, int by, bool descending)
{
    KConfigGroup group(m_config, QStringLiteral("FolderGroups"));
    const QString key = url.toString(QUrl::StripTrailingSlash);
    if (by == 0) {
        group.deleteEntry(key);
    } else {
        group.writeEntry(key, QStringLiteral("%1,%2").arg(by).arg(descending ? 1 : 0));
    }
    m_config->sync();
}

QStringList Settings::columnsFor(const QUrl &url) const
{
    const KConfigGroup group(m_config, QStringLiteral("FolderColumns"));
    return group.readEntry(url.toString(QUrl::StripTrailingSlash), QStringList());
}

void Settings::setColumnsFor(const QUrl &url, const QStringList &columns)
{
    KConfigGroup group(m_config, QStringLiteral("FolderColumns"));
    const QString key = url.toString(QUrl::StripTrailingSlash);
    if (columns.isEmpty()) {
        group.deleteEntry(key);
    } else {
        group.writeEntry(key, columns);
    }
    m_config->sync();
}

QStringList Settings::favourites() const
{
    return KConfigGroup(m_config, QStringLiteral("Home")).readEntry("Favourites", QStringList());
}

void Settings::setFavourites(const QStringList &urls)
{
    KConfigGroup(m_config, QStringLiteral("Home")).writeEntry("Favourites", urls);
    m_config->sync();
}

bool Settings::showRecent() const
{
    return KConfigGroup(m_config, QStringLiteral("Home")).readEntry("ShowRecent", true);
}

void Settings::setShowRecent(bool on)
{
    KConfigGroup(m_config, QStringLiteral("Home")).writeEntry("ShowRecent", on);
    m_config->sync();
}

bool Settings::showFrequent() const
{
    return KConfigGroup(m_config, QStringLiteral("Home")).readEntry("ShowFrequent", true);
}

void Settings::setShowFrequent(bool on)
{
    KConfigGroup(m_config, QStringLiteral("Home")).writeEntry("ShowFrequent", on);
    m_config->sync();
}

QHash<QString, QPair<int, qint64>> Settings::folderVisits() const
{
    QHash<QString, QPair<int, qint64>> visits;
    const KConfigGroup group(m_config, QStringLiteral("FolderVisits"));
    const QStringList keys = group.keyList();
    for (const QString &key : keys) {
        const QStringList value = group.readEntry(key, QString()).split(QLatin1Char(','));
        if (value.size() == 2) {
            visits.insert(key, {value.at(0).toInt(), value.at(1).toLongLong()});
        }
    }
    return visits;
}

void Settings::setFolderVisits(const QHash<QString, QPair<int, qint64>> &visits)
{
    m_config->deleteGroup(QStringLiteral("FolderVisits"));
    KConfigGroup group(m_config, QStringLiteral("FolderVisits"));
    for (auto it = visits.cbegin(); it != visits.cend(); ++it) {
        group.writeEntry(it.key(), QStringLiteral("%1,%2").arg(it.value().first).arg(it.value().second));
    }
    m_config->sync();
}
