/*
    SPDX-FileCopyrightText: 2026 Loomra OS Developers <dev@wildos.io>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "camerakey.h"

#include <input.h>
#include <wayland_server.h>

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>

#include <linux/input-event-codes.h>

// Older kernel headers stop short of the camera privacy keys.
#ifndef KEY_CAMERA_ACCESS_ENABLE
#define KEY_CAMERA_ACCESS_ENABLE 0x24b
#endif
#ifndef KEY_CAMERA_ACCESS_DISABLE
#define KEY_CAMERA_ACCESS_DISABLE 0x24c
#endif

namespace WildOS
{

CameraKey::CameraKey()
{
    KWin::input()->installInputEventSpy(this);
}

void CameraKey::keyboardKey(KWin::KeyboardKeyEvent *event)
{
    if (event->state != KWin::KeyboardKeyState::Pressed) {
        return;
    }
    const quint32 code = event->nativeScanCode;
    if (code != KEY_CAMERA_ACCESS_ENABLE && code != KEY_CAMERA_ACCESS_DISABLE) {
        return;
    }
    // The lock screen is its own process with its own display; Plasma's
    // would be drawn under it.
    if (KWin::waylandServer() && KWin::waylandServer()->isScreenLocked()) {
        return;
    }
    const bool on = code == KEY_CAMERA_ACCESS_ENABLE;
    auto message = QDBusMessage::createMethodCall(QStringLiteral("org.kde.plasmashell"), QStringLiteral("/org/kde/osdService"), QStringLiteral("org.kde.osdService"),
                                                  QStringLiteral("showText"));
    // The on-screen display puts its own words to these icons; the text is
    // for any other one.
    message << (on ? QStringLiteral("camera-on") : QStringLiteral("camera-off")) << (on ? QStringLiteral("Camera on") : QStringLiteral("Camera off"));
    // KWin never waits on another process.
    QDBusConnection::sessionBus().asyncCall(message);
}

}
