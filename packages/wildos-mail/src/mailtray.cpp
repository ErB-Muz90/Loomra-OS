#include "mailtray.h"

#include "workoffline.h"

#include <KStatusNotifierItem>
#include <QMenu>
#include <QSignalBlocker>

namespace
{
const QString icon = QStringLiteral("org.wildos.mail");
}

MailTray::MailTray(QObject *parent)
    : QObject(parent)
    , m_item(new KStatusNotifierItem(QStringLiteral("org.wildos.mail"), this))
{
    m_item->setCategory(KStatusNotifierItem::Communications);
    m_item->setIconByName(icon);
    m_item->setTitle(tr("Mail"));
    // Its own Quit and Restore would end Mail without saving drafts and
    // show a window that may not exist.
    m_item->setStandardActionsEnabled(false);

    auto *menu = new QMenu;
    menu->addAction(tr("Open Mail"), this, &MailTray::openRequested);
    m_offline = menu->addAction(tr("Work offline"));
    m_offline->setCheckable(true);
    connect(m_offline, &QAction::toggled, this, [](bool on) {
        WorkOffline::instance()->setActive(on);
    });
    menu->addSeparator();
    menu->addAction(tr("Quit Mail"), this, &MailTray::quitRequested);
    m_item->setContextMenu(menu);

    connect(m_item, &KStatusNotifierItem::activateRequested, this, &MailTray::openRequested);
    connect(WorkOffline::instance(), &WorkOffline::activeChanged, this, &MailTray::update);
    update();
}

void MailTray::setWindowShown(bool shown)
{
    if (shown != m_windowShown) {
        m_windowShown = shown;
        update();
    }
}

QString MailTray::activationToken() const
{
    return m_item->providedToken();
}

void MailTray::update()
{
    const bool offline = WorkOffline::instance()->active();
    {
        const QSignalBlocker block(m_offline);
        m_offline->setChecked(offline);
    }
    // The taskbar shows Active icons and keeps Passive ones behind its
    // arrow, as Windows does with Outlook's.
    m_item->setStatus(m_windowShown ? KStatusNotifierItem::Passive : KStatusNotifierItem::Active);
    m_item->setToolTip(icon, tr("Mail"), offline ? tr("Working offline") : tr("Checking for new mail"));
}
