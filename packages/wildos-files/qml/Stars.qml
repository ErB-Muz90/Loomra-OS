import QtQuick
import QtQuick.Shapes
import WildOS.UI as UI

// Windows' five rating stars. Clicking a star gives that many; clicking
// the one already given takes the rating away. Left and Right, or a
// number key from 0 to 5, do the same from the keyboard.
Row {
    id: stars

    // 0 to 5; -1 when several items are rated differently.
    property int value: 0
    property bool editable: false
    property real starSize: 16
    readonly property int shown: hoverValue > 0 ? hoverValue : Math.max(0, value)
    property int hoverValue: 0
    signal picked(int count)

    spacing: 2
    activeFocusOnTab: editable
    Accessible.role: editable ? Accessible.Slider : Accessible.StaticText
    Accessible.name: qsTr("Rating")
    Accessible.description: value < 0 ? qsTr("Multiple values") : value > 0 ? qsTr("%1 of 5 stars").arg(value) : qsTr("Unrated")

    Keys.onPressed: event => {
        if (!editable) {
            return;
        }
        const current = Math.max(0, value);
        if (event.key === Qt.Key_Right || event.key === Qt.Key_Up) {
            stars.picked(Math.min(5, current + 1));
        } else if (event.key === Qt.Key_Left || event.key === Qt.Key_Down) {
            stars.picked(Math.max(0, current - 1));
        } else if (event.key >= Qt.Key_0 && event.key <= Qt.Key_5) {
            stars.picked(event.key - Qt.Key_0);
        } else {
            return;
        }
        event.accepted = true;
    }

    Repeater {
        model: 5

        delegate: Item {
            id: star

            required property int index
            readonly property bool lit: index < stars.shown

            width: stars.starSize
            height: stars.starSize

            Shape {
                anchors.fill: parent
                preferredRendererType: Shape.GeometryRenderer

                ShapePath {
                    scale: Qt.size(stars.starSize / 24, stars.starSize / 24)
                    strokeColor: star.lit ? UI.Style.accent : UI.Style.inkSubtle
                    strokeWidth: 1.6
                    fillColor: star.lit ? UI.Style.accent : "transparent"
                    joinStyle: ShapePath.RoundJoin
                    PathSvg {
                        path: "M12 3.5l2.6 5.4 5.9.8-4.3 4.1 1 5.8L12 16.9l-5.2 2.7 1-5.8-4.3-4.1 5.9-.8z"
                    }
                }
            }

            MouseArea {
                anchors.fill: parent
                anchors.margins: -1
                enabled: stars.editable
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onContainsMouseChanged: stars.hoverValue = containsMouse ? star.index + 1 : 0
                onClicked: {
                    stars.forceActiveFocus();
                    stars.picked(stars.value === star.index + 1 ? 0 : star.index + 1);
                }
            }
        }
    }

    UI.FocusRing {
        visible: stars.activeFocus
        targetRadius: 4
    }
}
