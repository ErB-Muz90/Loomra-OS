/*
    SPDX-FileCopyrightText: 2026 Loomra OS Developers <dev@wildos.io>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "keyboardlight.h"

#include <input.h>

#include <KConfigGroup>
#include <KSharedConfig>

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>

namespace WildOS
{

namespace
{
const QString service = QStringLiteral("org.kde.Solid.PowerManagement");
const QString path = QStringLiteral("/org/kde/Solid/PowerManagement/Actions/KeyboardBrightnessControl");
const QString interface = QStringLiteral("org.kde.Solid.PowerManagement.Actions.KeyboardBrightnessControl");

// Until Settings has been changed: the wait Windows laptops commonly ship
// with. Settings shows the same.
constexpr int defaultSeconds = 30;

QDBusMessage call(const QString &method)
{
    return QDBusMessage::createMethodCall(service, path, interface, method);
}

void setBrightness(int value)
{
    // Silent: no brightness pop-up for a light going off or on by itself.
    QDBusMessage message = call(QStringLiteral("setKeyboardBrightnessSilent"));
    message << value;
    QDBusConnection::sessionBus().asyncCall(message);
}
}

KeyboardLight::KeyboardLight()
    : m_configWatcher(KConfigWatcher::create(KSharedConfig::openConfig(QStringLiteral("wildosrc"))))
{
    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, &KeyboardLight::turnOff);
    connect(m_configWatcher.get(), &KConfigWatcher::configChanged, this, [this](const KConfigGroup &group) {
        if (group.name() == QLatin1String("KeyboardLight")) {
            loadConfig();
        }
    });
    loadConfig();
}

KeyboardLight::~KeyboardLight()
{
    if (m_installed) {
        KWin::input()->uninstallInputEventSpy(this);
    }
}

void KeyboardLight::loadConfig()
{
    const int seconds = m_configWatcher->config()->group(QStringLiteral("KeyboardLight")).readEntry("OffAfter", defaultSeconds);
    // A light already off for the old wait comes back on at once.
    activity();
    if (seconds > 0) {
        m_timer.setInterval(seconds * 1000);
        if (!m_installed) {
            KWin::input()->installInputEventSpy(this);
            m_installed = true;
        }
        m_timer.start();
    } else {
        m_timer.stop();
        if (m_installed) {
            KWin::input()->uninstallInputEventSpy(this);
            m_installed = false;
        }
    }
}

void KeyboardLight::activity()
{
    if (m_saved >= 0) {
        setBrightness(m_saved);
        m_saved = -1;
    }
    if (m_installed) {
        m_timer.start();
    }
}

void KeyboardLight::turnOff()
{
    // A PC without a keyboard light has no maximum; one turned off by hand
    // stays as it is. Asked without waiting, so KWin never blocks on it.
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call(QStringLiteral("keyboardBrightness"))), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *watcher) {
        watcher->deleteLater();
        const QDBusPendingReply<int> reply = *watcher;
        // Typing again before the answer came back keeps the light on.
        if (reply.isError() || reply.value() <= 0 || m_timer.isActive()) {
            return;
        }
        m_saved = reply.value();
        setBrightness(0);
    });
}

void KeyboardLight::pointerMotion(KWin::PointerMotionEvent *)
{
    activity();
}

void KeyboardLight::pointerButton(KWin::PointerButtonEvent *)
{
    activity();
}

void KeyboardLight::pointerAxis(KWin::PointerAxisEvent *)
{
    activity();
}

void KeyboardLight::keyboardKey(KWin::KeyboardKeyEvent *)
{
    activity();
}

void KeyboardLight::touchDown(qint32, const QPointF &, std::chrono::microseconds)
{
    activity();
}

}
