import QtQuick
import QtQuick.Effects
import QtQuick.Layouts
import WildOS.UI as UI
import org.wildos.edgewidgets

// The linked phone, short (model .w-phone): a small picture of the phone's
// screen, its name with signal and battery, then the newest text and the
// last missed call, or "You're all caught up" when there is nothing new.
// Only offered once a phone is paired. A click opens the phone's page in
// Settings, until the phone can open full size in a window of its own, and
// marks what was new as seen.
//
// The signal bars show only while the phone reports a mobile network. The
// frame shows the picture of its home screen the phone sends when it
// connects, kept from then on, and holds the accent until the first one
// arrives. Nothing is drawn made up.
EdgeWidget {
    id: widget

    title: qsTr("Phone")
    iconName: "phone"
    stripWidth: 270
    available: phone.available
    implicitHeight: topPadding + bottomPadding + Math.max(frame.height + 6, column.implicitHeight)

    PhoneState {
        id: phone
        watching: widget.visible && widget.available && !widget.editing
    }

    readonly property bool caughtUp: !phone.messageNew && !phone.callNew

    // Who, in medium weight, then what (the model's .msg).
    component Line: RowLayout {
        id: line
        property string lead
        property string rest
        property color color: UI.Style.ink
        spacing: 4

        UI.Label {
            visible: line.lead.length > 0
            Layout.maximumWidth: column.width * 0.6
            size: 12.5
            color: line.color
            font.weight: UI.Style.weightMedium
            elide: Text.ElideRight
            text: line.lead
        }

        UI.Label {
            Layout.fillWidth: true
            size: 12.5
            color: line.color
            font.features: ({ "tnum": 1 })
            elide: Text.ElideRight
            text: line.rest
        }
    }

    MouseArea {
        x: -widget.leftPadding
        y: -widget.topPadding
        width: widget.width
        height: widget.height
        enabled: !widget.editing
        cursorShape: Qt.PointingHandCursor
        onClicked: phone.open()
    }

    // The model's .pf at 34px: the screen to its edges with 6px corners,
    // ringed by the phone's edge (1.5px) and its dark bezel (3px).
    Item {
        id: frame
        x: 3
        y: 3
        width: 34
        height: Math.round(width * 1688 / 780)
        opacity: phone.reachable ? 1 : 0.55

        Rectangle {
            anchors.fill: parent
            anchors.margins: -3
            radius: 9
            color: "#0b0c10"
        }

        Rectangle {
            anchors.fill: parent
            anchors.margins: -1.5
            radius: 7.5
            color: Qt.alpha(UI.Style.ink, 0.22)
        }

        Rectangle {
            id: screenMask
            anchors.fill: parent
            radius: 6
            visible: !screenShown.visible
            gradient: Gradient {
                GradientStop { position: 0; color: widget.accent }
                GradientStop { position: 1; color: widget.accentDeep }
            }
        }

        Image {
            id: screenPicture
            anchors.fill: parent
            asynchronous: true
            cache: false
            fillMode: Image.PreserveAspectCrop
            sourceSize.width: 160
            source: phone.screen
            visible: false
        }

        MultiEffect {
            id: screenShown
            anchors.fill: parent
            source: screenPicture
            visible: screenPicture.status === Image.Ready && phone.screen.toString().length > 0
            maskEnabled: true
            maskSource: roundMask
        }

        Rectangle {
            id: roundMask
            width: frame.width
            height: frame.height
            radius: 6
            visible: false
            layer.enabled: true
        }
    }

    ColumnLayout {
        id: column
        anchors.left: frame.right
        anchors.leftMargin: 13
        anchors.right: parent.right
        // The name, signal and battery line up with the top of the picture
        // whether one line or two follow, rather than sliding down to the
        // middle when there is nothing new.
        anchors.top: frame.top
        spacing: 4

        EdgeHeading {
            id: heading
            Layout.fillWidth: true
            text: phone.name.length > 0 ? phone.name : widget.title
            iconName: widget.iconName

            // Four bars 3px wide, 2px apart, 4 to 11px tall; the ones not
            // lit at a third.
            Row {
                visible: phone.signal >= 0
                y: 2
                height: 11
                spacing: 2
                Accessible.role: Accessible.Indicator
                Accessible.name: qsTr("Signal %1 of 4").arg(phone.signal)

                Repeater {
                    model: 4

                    Rectangle {
                        required property int index
                        anchors.bottom: parent.bottom
                        width: 3
                        height: [4, 6, 8, 11][index]
                        radius: 1
                        color: UI.Style.ink
                        opacity: index < phone.signal ? 1 : 0.3
                    }
                }
            }

            UI.Label {
                visible: phone.battery >= 0
                size: 11.5
                color: UI.Style.inkMuted
                font.weight: UI.Style.weightMedium
                font.features: ({ "tnum": 1 })
                text: qsTr("%1%").arg(phone.battery)
            }
        }

        Line {
            Layout.fillWidth: true
            visible: phone.messageNew
            lead: phone.messageFrom
            rest: phone.messageText
        }

        Line {
            Layout.fillWidth: true
            visible: phone.callNew
            color: UI.Style.inkMuted
            lead: qsTr("Missed call")
            rest: Qt.locale(UI.RegionFormat.time).toString(phone.callWhen, UI.TimeFormat.shortFormat)
        }
    }

    // The model's .empty: a bell with a tick and "You're all caught up", kept
    // to the left and centred in the room below the name, signal and battery.
    RowLayout {
        id: caughtUpRow
        readonly property real room: column.y + heading.height + column.spacing
        anchors.left: column.left
        anchors.right: column.right
        y: room + Math.max(0, (frame.y + frame.height - room - height) / 2)
        visible: widget.caughtUp
        spacing: 8

        UI.Glyph {
            Layout.preferredWidth: 16
            Layout.preferredHeight: 16
            Layout.alignment: Qt.AlignVCenter
            path: "M6 9a6 6 0 0 1 12 0c0 6 2.5 7 2.5 7h-17S6 15 6 9zM10 20a2 2 0 0 0 4 0M9.5 11.5l1.8 1.8 3.2-3.3"
            strokeWidth: 2
            color: UI.Style.inkMuted
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 0

            UI.Label {
                Layout.fillWidth: true
                size: 12.5
                font.weight: UI.Style.weightMedium
                elide: Text.ElideRight
                text: qsTr("You're all caught up")
            }

            UI.Label {
                Layout.fillWidth: true
                // "You're all caught up" says enough on its own; only a phone
                // out of reach gets a second line.
                visible: !widget.strip && !phone.reachable
                size: 12
                color: UI.Style.inkMuted
                elide: Text.ElideRight
                text: qsTr("Not connected")
            }
        }
    }
}
