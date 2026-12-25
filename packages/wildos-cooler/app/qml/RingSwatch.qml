import QtQuick
import QtQuick.Shapes
import QtQuick.Templates as T
import WildOS.UI as UI

// One ready-made ring colour: a rounded square running from its first
// colour to its second, corner to corner, ringed when it is the one in use.
T.AbstractButton {
    id: swatch

    property color from
    property color to
    property bool selected: false

    implicitWidth: 34
    implicitHeight: 34
    padding: 0
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus
    Accessible.role: Accessible.RadioButton
    Accessible.name: text
    Accessible.checked: selected

    UI.Tooltip {
        visible: swatch.hovered
        text: swatch.text
    }

    background: Item {
        Rectangle {
            visible: swatch.selected
            anchors.fill: parent
            anchors.margins: -4
            radius: 12
            color: "transparent"
            border.width: 2
            border.color: UI.Style.accent
        }

        Shape {
            anchors.fill: parent
            preferredRendererType: Shape.GeometryRenderer
            ShapePath {
                strokeColor: UI.Style.tone(0.25)
                strokeWidth: 1
                fillGradient: LinearGradient {
                    x1: 0; y1: 0; x2: 34; y2: 34
                    GradientStop { position: 0; color: swatch.from }
                    GradientStop { position: 1; color: swatch.to }
                }
                PathRectangle { x: 0.5; y: 0.5; width: 33; height: 33; radius: 9 }
            }
        }

        UI.FocusRing {
            visible: swatch.visualFocus
            targetRadius: 9
        }
    }
}
