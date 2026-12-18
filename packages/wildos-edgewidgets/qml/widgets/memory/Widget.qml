import QtQuick
import QtQuick.Window
import WildOS.UI as UI
import org.wildos.edgewidgets

// Memory in use out of what the PC has, with a bar.
EdgeWidget {
    id: widget

    readonly property bool strip: shape === "strip"
    readonly property bool shown: visible && Window.window !== null && Window.window.visible
    readonly property real padX: strip ? 12 : 13
    readonly property real padY: strip ? 9 : 11
    readonly property real gib: 1024 * 1024 * 1024

    title: qsTr("Memory")
    iconName: "memory"
    stripWidth: 160
    implicitHeight: content.height + 2 * padY

    Uses {
        reading: Memory
        when: widget.shown
    }

    component Label: Text {
        font.family: UI.Style.fontFamily
        font.pixelSize: 13
        font.features: ({ "tnum": 1 })
        color: UI.Style.ink
        elide: Text.ElideRight
    }

    Column {
        id: content

        x: 0
        y: 0
        width: widget.width - 2 * widget.padX
        spacing: widget.strip ? 4 : 6

        Row {
            height: 15
            spacing: 6

            UI.Icon {
                anchors.verticalCenter: parent.verticalCenter
                name: widget.iconName
                size: 13
                color: UI.Style.inkMuted
            }

            Label {
                anchors.verticalCenter: parent.verticalCenter
                text: widget.title
                font.pixelSize: 12
                font.weight: UI.Style.weightMedium
                color: UI.Style.inkMuted
            }
        }

        Label {
            width: parent.width
            text: qsTr("%1 GB").arg((Memory.used / widget.gib).toLocaleString(Qt.locale(UI.RegionFormat.numeric), "f", 1))
            font.pixelSize: widget.strip ? 23 : 27
            font.weight: UI.Style.weightLight
        }

        // The kernel keeps some memory for itself, so the total it reports
        // is a little under what is fitted; the whole number above is the
        // figure on the box.
        Label {
            width: parent.width
            text: qsTr("of %1 GB").arg(Math.ceil(Memory.total / widget.gib))
            font.pixelSize: 12
            color: UI.Style.inkMuted
            visible: Memory.total > 0
        }

        Rectangle {
            width: parent.width
            height: 5
            radius: 3
            color: UI.Style.surfaceTrack
            clip: true

            Rectangle {
                height: parent.height
                width: Memory.total > 0 ? parent.width * Memory.used / Memory.total : 0
                radius: 3
                color: UI.Style.accent

                Behavior on width {
                    enabled: widget.animate
                    NumberAnimation { duration: 800; easing: UI.Style.easeOut }
                }
            }
        }
    }
}
