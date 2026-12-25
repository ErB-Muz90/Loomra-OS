pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Effects
import QtQuick.Shapes
import WildOS.UI as UI
import org.kde.plasma.private.mpris as Mpris
import org.wildos.edgewidgets

// Whatever is playing, from MPRIS on the session bus through Plasma's media
// module: the player Plasma treats as current, the one the media keys and
// the lock screen control. Art, title and artist, a level meter, previous,
// play or pause, next, and how far through the track is (model .w-play).
// The meter is decoration: it moves only while something plays and
// `animate` is true, and is never driven by the sound itself.
EdgeWidget {
    id: widget

    title: qsTr("Now playing")
    iconName: "music"
    stripWidth: 250
    implicitHeight: topPadding + bottomPadding + column.implicitHeight

    property Item player: null
    readonly property var current: player ? player.model : null
    readonly property var container: current ? current.container : null
    readonly property bool playing: current !== null && current.playbackStatus === Mpris.PlaybackStatus.Playing
    readonly property bool hasTrack: current !== null && current.playbackStatus > Mpris.PlaybackStatus.Stopped
    readonly property real length: container ? Number(container.length) || 0 : 0
    readonly property real position: container ? Number(container.position) || 0 : 0

    Repeater {
        model: Mpris.MultiplexerModel {}

        delegate: Item {
            id: entry
            required property var model
            Component.onCompleted: widget.player = entry
            Component.onDestruction: {
                if (widget.player === entry) {
                    widget.player = null;
                }
            }
        }
    }

    // MPRIS players report the position only when asked; once a second
    // while the bar can be seen moving.
    Timer {
        running: widget.playing && widget.animate && widget.length > 0
        repeat: true
        interval: 1000
        onTriggered: {
            if (widget.container && typeof widget.container.updatePosition === "function") {
                widget.container.updatePosition();
            }
        }
    }

    Column {
        id: column
        width: parent.width
        height: widget.strip ? parent.height : implicitHeight
        spacing: widget.spacing

        Row {
            id: top
            width: parent.width
            spacing: 10

            Item {
                id: artBox
                width: 42
                height: 42

                // No cover: a tile in the theme's accent with a note on it,
                // where the model has its gradient.
                // A track without a cover gets the model's own art: a sweep of
                // the theme's accent round a point low and left of centre.
                Shape {
                    anchors.fill: parent
                    visible: art.status !== Image.Ready
                    preferredRendererType: Shape.GeometryRenderer

                    ShapePath {
                        strokeWidth: -1
                        fillGradient: ConicalGradient {
                            centerX: artBox.width * 0.4
                            centerY: artBox.height * 0.6
                            angle: 240
                            GradientStop { position: 0; color: UI.Style.accent }
                            GradientStop { position: 0.33; color: "#7b5cff" }
                            GradientStop { position: 0.67; color: widget.accentDeep }
                            GradientStop { position: 1; color: UI.Style.accent }
                        }
                        PathRectangle {
                            width: artBox.width
                            height: artBox.height
                            radius: 8
                        }
                    }
                }

                Image {
                    id: art
                    anchors.fill: parent
                    asynchronous: true
                    fillMode: Image.PreserveAspectCrop
                    sourceSize: Qt.size(84, 84)
                    source: widget.current ? widget.current.artUrl : ""
                    visible: false
                }

                // Rounded like the model's tile.
                MultiEffect {
                    anchors.fill: parent
                    source: art
                    visible: art.status === Image.Ready
                    maskEnabled: true
                    maskSource: artMask
                }

                Rectangle {
                    id: artMask
                    width: artBox.width
                    height: artBox.height
                    radius: 8
                    visible: false
                    layer.enabled: true
                }

                MouseArea {
                    anchors.fill: parent
                    enabled: !widget.editing && widget.current !== null && widget.current.canRaise === true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: widget.container.Raise()
                }
            }

            Column {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - artBox.width - meter.width - parent.spacing * 2
                spacing: 1

                UI.Label {
                    width: parent.width
                    size: 13.5
                    font.weight: UI.Style.weightMedium
                    text: !widget.current ? qsTr("Nothing playing")
                        : widget.current.track.length > 0 ? widget.current.track
                        : widget.hasTrack ? qsTr("Untitled") : qsTr("Nothing playing")
                }
                UI.Label {
                    width: parent.width
                    visible: text.length > 0
                    size: 12
                    color: UI.Style.inkMuted
                    text: widget.current ? (widget.current.artist || widget.current.identity || "") : ""
                }
            }

            // Four bars, as the model draws them; at rest when paused.
            Item {
                id: meter
                anchors.verticalCenter: parent.verticalCenter
                width: 26
                height: 22
                property real t: 0

                FrameAnimation {
                    running: widget.playing && widget.animate
                    onTriggered: meter.t += frameTime
                }

                Repeater {
                    model: 4

                    Rectangle {
                        required property int index
                        readonly property real level: widget.playing
                            ? 0.25 + 0.7 * Math.abs(Math.sin(meter.t * (2.2 + index * 0.7) + index * 1.7)) : 0.25
                        x: index * meter.width / 7 * 1.9
                        width: meter.width / 7
                        height: meter.height * level
                        y: meter.height - height
                        radius: width / 2
                        color: UI.Style.accent
                    }
                }
            }
        }

        // The strip pushes the controls to the bottom, as the model does.
        Row {
            id: controls
            width: parent.width
            spacing: 12
            enabled: widget.current !== null && widget.current.canControl !== false && !widget.editing

            Row {
                id: buttons
                anchors.verticalCenter: parent.verticalCenter
                spacing: 4

                MediaButton {
                    iconName: "media-previous"
                    tip: qsTr("Previous track")
                    enabled: widget.current !== null && widget.current.canGoPrevious
                    onClicked: widget.container.Previous()
                }
                MediaButton {
                    iconName: widget.playing ? "media-pause" : "play"
                    tip: widget.playing ? qsTr("Pause") : qsTr("Play")
                    onClicked: widget.container.PlayPause()
                }
                MediaButton {
                    iconName: "media-next"
                    tip: qsTr("Next track")
                    enabled: widget.current !== null && widget.current.canGoNext
                    onClicked: widget.container.Next()
                }
            }

            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - buttons.width - parent.spacing
                height: 5
                radius: 3
                color: UI.Style.surfaceTrack
                visible: widget.length > 0

                Rectangle {
                    width: parent.width * Math.max(0, Math.min(1, widget.position / widget.length))
                    height: parent.height
                    radius: 3
                    color: UI.Style.accent
                }
            }
        }
    }

    component MediaButton: UI.IconButton {
        width: 23
        height: 23
        iconSize: 17
        iconColor: UI.Style.ink
    }
}
