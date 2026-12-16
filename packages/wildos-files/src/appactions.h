#pragma once

#include <QList>
#include <QObject>
#include <QPointer>
#include <QQmlEngine>
#include <QUrl>
#include <QVariantList>

#include <memory>

class KFileItemActions;
class QAction;
class QMenu;

// What other apps add to the right-click menu, as 7-Zip or VS Code do on
// Windows: KDE apps' service menus and file item plugins, read through
// KIO. The actions are gathered into a menu that is never shown and handed
// to the QML menu as entries, so the menu stays Files' own.
class AppActions : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

public:
    explicit AppActions(QObject *parent = nullptr);
    ~AppActions() override;

    // Menu entries for the items: { text, themeIcon, enabled, checked,
    // action } or { text, themeIcon, submenu: [...] } or { separator }.
    // The actions stay valid until the next call.
    Q_INVOKABLE QVariantList entriesFor(const QList<QUrl> &urls);
    Q_INVOKABLE void trigger(int action);

private:
    QVariantList entries(const QList<QAction *> &actions, int depth);

    std::unique_ptr<KFileItemActions> m_itemActions;
    std::unique_ptr<QMenu> m_menu;
    QList<QPointer<QAction>> m_actions;
};
