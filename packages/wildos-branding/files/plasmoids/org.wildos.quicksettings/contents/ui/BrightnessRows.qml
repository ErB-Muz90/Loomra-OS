pragma ComponentBehavior: Bound

import QtQuick
import WildOS.UI as UI

// The brightness sliders of the flyout. One screen: the design's single row,
// a sun and a slider. Several (a laptop and a monitor, or two monitors): a
// slider for each, under the screen's name, with a link button on the first
// that swaps them for one slider moving every screen together.
//
// Laid out by hand like the rest of the flyout: each slider is a 44 px item
// whose visible 20 px sit 12 px in from its top and bottom, and rows are
// spaced 32 px apart. `pitch` is how far the next row (the volume) starts
// below this item's top.
Item {
    id: rows

    required property var power
    required property var quick

    readonly property var screens: power ? power.screens : []
    readonly property bool several: screens.length > 1
    readonly property bool linked: several && quick.linkBrightness
    // A name above each slider only when there is more than one.
    readonly property real captionHeight: several ? 22 : 0
    readonly property var entries: linked ? [null] : screens
    readonly property real pitch: entries.length * (captionHeight + 32)

    implicitHeight: pitch - 32 + 44

    readonly property string linkGlyph: "M10 14a4 4 0 0 0 5.66 0l3-3a4 4 0 0 0-5.66-5.66l-1 1M14 10a4 4 0 0 0-5.66 0l-3 3a4 4 0 0 0 5.66 5.66l1-1"

    Repeater {
        model: rows.entries

        Item {
            id: entry

            required property var modelData
            required property int index

            // Null for the one slider of linked screens, which follows the
            // first screen and sets them all.
            readonly property QtObject screen: modelData ? modelData : (rows.screens.length > 0 ? rows.screens[0] : null)
            readonly property string title: modelData ? modelData.label : qsTr("All screens")

            y: index * (rows.captionHeight + 32)
            width: rows.width
            height: rows.captionHeight + 44

            UI.Label {
                visible: rows.several
                x: 32
                y: 12 - 2
                width: parent.width - x - (link.visible ? link.width + 4 : 0)
                elide: Text.ElideRight
                text: entry.title
                size: 12
                color: UI.Style.inkMuted
            }

            UI.IconButton {
                id: link
                visible: rows.several && entry.index === 0
                // Above the slider, whose 44 px reach up under the button's
                // lower half.
                z: 1
                anchors.right: parent.right
                y: 12 + 8 - height / 2
                width: 28
                height: 24
                iconSize: 16
                glyph: rows.linkGlyph
                checkable: true
                checked: rows.linked
                tip: rows.linked ? qsTr("Set each screen on its own") : qsTr("Move all screens together")
                onClicked: rows.quick.setLinkBrightness(!rows.linked)
            }

            // Scrolling over the sun changes this screen, or every screen
            // when they are linked.
            MouseArea {
                x: 0
                y: rows.captionHeight + 22 - height / 2
                width: 24
                height: 32
                acceptedButtons: Qt.NoButton
                onWheel: wheel => {
                    const delta = wheel.angleDelta.y !== 0 ? wheel.angleDelta.y : -wheel.angleDelta.x;
                    rows.quick.stepBrightness(delta, entry.modelData ? entry.modelData.displayName : "");
                }

                UI.Glyph {
                    anchors.verticalCenter: parent.verticalCenter
                    x: 0
                    width: 18
                    height: 18
                    path: Icons.sun
                    strokeWidth: 2
                }
            }

            UI.Slider {
                id: slider
                anchors.left: parent.left
                anchors.leftMargin: 32
                anchors.right: parent.right
                y: rows.captionHeight
                height: 44
                flat: true
                wheelEnabled: true
                accessibleName: rows.several ? qsTr("Brightness of %1").arg(entry.title) : qsTr("Brightness")
                from: 1
                onMoved: {
                    if (entry.modelData) {
                        rows.power.setScreenPercent(entry.modelData.displayName, Math.round(value));
                    } else {
                        rows.power.setAllPercent(Math.round(value));
                    }
                }
            }

            // Follows the screen, except while a finger or the pointer holds
            // the knob: what the screen reports then is a step behind the
            // drag and would pull the knob back.
            Binding {
                target: slider
                property: "value"
                value: entry.screen ? rows.power.currentPercent(entry.screen) : 0
                when: !slider.pressed
                restoreMode: Binding.RestoreNone
            }
        }
    }
}
