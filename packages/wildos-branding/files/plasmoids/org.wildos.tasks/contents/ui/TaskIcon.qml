/*
    SPDX-FileCopyrightText: 2026 Loomra OS <dev@wildos.io>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

import QtQuick
import QtQuick.Window
import WildOS.UI as UI

// An app's icon on its taskbar button, sized by the artwork's visible shape
// so every app sits at the same height whatever padding its icon file has.
//
// ThemeIcon lets a wide icon (Mail, Terminal, Slides) run up to a quarter
// wider than it is tall, but it cannot draw past its own box: a box only
// the icon's height cut the sides off those. So the box is a quarter wider
// and the icon takes Style.icon of it, the same size as before.
//
// The box is also a whole number of screen pixels and sits on whole screen
// pixels at 125% and 150%. A 21 px icon is 26.25 screen pixels at 125%, and
// a box that lands between pixels is resampled on its way to the screen,
// which softens every edge in it.
UI.ThemeIcon {
    id: icon

    // The button the icon sits in the middle of.
    required property Item button

    readonly property real dpr: Screen.devicePixelRatio > 0 ? Screen.devicePixelRatio : 1
    readonly property int box: {
        let side = Math.ceil(Style.icon * 1.25);
        for (let tries = 0; tries < 8 && Math.abs(side * dpr - Math.round(side * dpr)) > 0.01; ++tries) {
            ++side;
        }
        return side;
    }
    // Where the button's corner is in the window, which every ancestor's
    // move changes.
    property point origin: Qt.point(0, 0)
    property var watched: []

    trim: true
    width: box
    height: box
    contentScale: Style.icon / box
    x: Math.round((origin.x + (button.width - box) / 2) * dpr) / dpr - origin.x
    y: Math.round((origin.y + (button.height - box) / 2) * dpr) / dpr - origin.y

    function realign(): void {
        if (button && button.parent) {
            origin = button.mapToItem(null, 0, 0);
        }
    }

    function watch(): void {
        unwatch();
        const items = [];
        for (let item = button; item; item = item.parent) {
            item.xChanged.connect(realign);
            item.yChanged.connect(realign);
            item.parentChanged.connect(watch);
            items.push(item);
        }
        watched = items;
        realign();
    }

    function unwatch(): void {
        // An ancestor may already be gone when the taskbar closes.
        for (const item of watched) {
            try {
                item.xChanged.disconnect(realign);
                item.yChanged.disconnect(realign);
                item.parentChanged.disconnect(watch);
            } catch (error) {
            }
        }
        watched = [];
    }

    onDprChanged: realign()
    Component.onCompleted: watch()
    Component.onDestruction: unwatch()
}
