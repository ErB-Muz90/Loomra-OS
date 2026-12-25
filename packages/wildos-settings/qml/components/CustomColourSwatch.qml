import QtQuick
import QtQuick.Shapes
import QtQuick.Templates as T
import WildOS.UI as UI

// The last disc of a colour picker row: a rainbow with a plus that opens the
// colour picker, or, once a colour of your own is in use, that colour,
// ringed as a chosen disc is.
T.AbstractButton {
    id: custom

    property int size: 32
    property color colour
    property bool chosen: false

    width: size
    height: size
    padding: 0
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus
    Accessible.role: Accessible.RadioButton
    Accessible.name: qsTr("Your own colour")
    Accessible.checked: chosen

    background: Item {
        Shape {
            anchors.fill: parent
            visible: !custom.chosen
            preferredRendererType: Shape.GeometryRenderer
            scale: custom.hovered ? 1.06 : 1
            Behavior on scale {
                NumberAnimation { duration: UI.Style.hoverDuration }
            }

            ShapePath {
                strokeColor: "transparent"
                fillGradient: ConicalGradient {
                    centerX: custom.width / 2
                    centerY: custom.height / 2
                    angle: 90
                    GradientStop { position: 0 / 6; color: "#ff5f5f" }
                    GradientStop { position: 1 / 6; color: "#ffd35f" }
                    GradientStop { position: 2 / 6; color: "#7fe07f" }
                    GradientStop { position: 3 / 6; color: "#5fd5ff" }
                    GradientStop { position: 4 / 6; color: "#7f8fff" }
                    GradientStop { position: 5 / 6; color: "#e07fe0" }
                    GradientStop { position: 6 / 6; color: "#ff5f5f" }
                }
                PathAngleArc {
                    centerX: custom.width / 2
                    centerY: custom.height / 2
                    radiusX: custom.width / 2
                    radiusY: custom.height / 2
                    startAngle: 0
                    sweepAngle: 360
                }
            }
        }

        Rectangle {
            visible: custom.chosen
            anchors.fill: parent
            radius: width / 2
            color: custom.down ? Qt.darker(custom.colour, 1.08)
                 : custom.hovered ? Qt.lighter(custom.colour, 1.08)
                 : custom.colour

            Rectangle {
                anchors.fill: parent
                anchors.margins: -5
                radius: width / 2
                color: "transparent"
                border.width: 2
                border.color: custom.colour
            }
        }

        UI.FocusRing {
            visible: custom.visualFocus
            anchors.fill: parent
            anchors.margins: custom.chosen ? -8 : -4
            targetRadius: width / 2
        }
    }

    UI.Icon {
        anchors.centerIn: parent
        visible: !custom.chosen
        name: "plus"
        size: 14
        strokeWidth: 2.4
        color: "#ffffff"
    }

    UI.Tooltip {
        text: qsTr("Your own colour")
        visible: custom.hovered
    }
}
