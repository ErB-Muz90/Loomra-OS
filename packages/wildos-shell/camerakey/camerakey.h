/*
    SPDX-FileCopyrightText: 2026 Loomra OS Developers <dev@wildos.io>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <input_event.h>
#include <input_event_spy.h>
#include <plugin.h>

namespace WildOS
{

// The camera privacy key some laptops have (HP, Lenovo and others send
// KEY_CAMERA_ACCESS_ENABLE and KEY_CAMERA_ACCESS_DISABLE once the firmware
// has switched the camera), shown as "Camera on" or "Camera off" in the
// volume pill's place, as Windows does. Qt has no key for these codes, so
// no global shortcut can catch them and Plasma shows nothing; KWin sees
// every key first, so this watches there and asks Plasma's on-screen
// display. It only watches: the key still goes on as before.
class CameraKey : public KWin::Plugin, public KWin::InputEventSpy
{
    Q_OBJECT

public:
    CameraKey();

    void keyboardKey(KWin::KeyboardKeyEvent *event) override;
};

}
