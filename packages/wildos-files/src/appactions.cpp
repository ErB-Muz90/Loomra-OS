#include "appactions.h"

#include <KFileItem>
#include <KFileItemActions>
#include <KFileItemListProperties>
#include <KLocalizedString>
#include <QAction>
#include <QMenu>

namespace
{
// Plugins whose entries Files already has in its own words: Archive's
// compress and extract, Share, Send to device, and opening as an
// administrator, which Files offers where a folder needs it. Dolphin's
// Move to new folder is left out because File Explorer has no such entry
// and it shows even where nothing can be moved. Those hidden
// for every KDE app (activities, tags, Forget and the like) are switched
// off in /etc/xdg/kservicemenurc, which KIO reads itself.
const QStringList &duplicates()
{
    static const QStringList ids = {
        QStringLiteral("compressfileitemaction"),
        QStringLiteral("extractfileitemaction"),
        QStringLiteral("sharefileitemaction"),
        QStringLiteral("kdeconnectfileitemaction"),
        QStringLiteral("kdeconnectsendfile"),
        QStringLiteral("kio-admin"),
        QStringLiteral("tagsfileitemaction"),
        QStringLiteral("forgetfileitemaction"),
        QStringLiteral("kactivitymanagerd_fileitem_linking_plugin"),
        QStringLiteral("movetonewfolderitemaction"),
    };
    return ids;
}

// KIO puts service menus into an "Actions" submenu once there are more
// than three; Windows lists apps' entries in the menu itself.
bool actionsSubmenu(const QAction *action)
{
    if (action->objectName() == QLatin1String("actions_submenu")) {
        return true;
    }
    return KLocalizedString::removeAcceleratorMarker(action->text())
        == KLocalizedString::removeAcceleratorMarker(i18ndc("kio6", "@title:menu", "&Actions"));
}

// The icon's theme name, which the QML menu loads itself; icons that are
// not from the theme are left out rather than shown wrong.
QString iconName(const QAction *action)
{
    return action->icon().name();
}
}

AppActions::AppActions(QObject *parent)
    : QObject(parent)
{
}

AppActions::~AppActions() = default;

QVariantList AppActions::entriesFor(const QList<QUrl> &urls)
{
    m_actions.clear();
    m_menu.reset();
    m_itemActions.reset();
    if (urls.isEmpty()) {
        return {};
    }
    KFileItemList items;
    for (const QUrl &url : urls) {
        if (!url.isValid()) {
            return {};
        }
        items.append(KFileItem(url));
    }
    m_itemActions = std::make_unique<KFileItemActions>();
    m_itemActions->setItemListProperties(KFileItemListProperties(items));
    m_menu = std::make_unique<QMenu>();
    m_itemActions->addActionsTo(m_menu.get(), KFileItemActions::MenuActionSource::All, {}, duplicates());

    QList<QAction *> top;
    for (QAction *action : m_menu->actions()) {
        if (action->menu() && actionsSubmenu(action)) {
            top.append(action->menu()->actions());
        } else {
            top.append(action);
        }
    }
    return entries(top, 0);
}

QVariantList AppActions::entries(const QList<QAction *> &actions, int depth)
{
    QVariantList list;
    for (QAction *action : actions) {
        if (!action->isVisible()) {
            continue;
        }
        if (action->isSeparator()) {
            // No separator first, last or twice in a row.
            if (!list.isEmpty() && !list.constLast().toMap().contains(QStringLiteral("separator"))) {
                list.append(QVariantMap{{QStringLiteral("separator"), true}});
            }
            continue;
        }
        QVariantMap entry{
            {QStringLiteral("text"), KLocalizedString::removeAcceleratorMarker(action->text())},
            {QStringLiteral("themeIcon"), iconName(action)},
            {QStringLiteral("enabled"), action->isEnabled()},
        };
        if (action->menu()) {
            // Our menus go two levels deep at most.
            const QVariantList sub = depth < 1 ? entries(action->menu()->actions(), depth + 1) : QVariantList();
            if (sub.isEmpty()) {
                continue;
            }
            entry.insert(QStringLiteral("submenu"), sub);
        } else {
            if (action->isCheckable()) {
                entry.insert(QStringLiteral("checked"), action->isChecked());
            }
            entry.insert(QStringLiteral("action"), m_actions.size());
            m_actions.append(action);
        }
        list.append(entry);
    }
    while (!list.isEmpty() && list.constLast().toMap().contains(QStringLiteral("separator"))) {
        list.removeLast();
    }
    return list;
}

void AppActions::trigger(int action)
{
    if (action >= 0 && action < m_actions.size() && m_actions.at(action)) {
        m_actions.at(action)->trigger();
    }
}
