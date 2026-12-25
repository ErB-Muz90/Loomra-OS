import QtQuick
import QtQuick.Shapes
import QtQuick.Window
import WildOS.UI as UI
import org.wildos.edgewidgets

// Download and upload speed now, and the last minute of both as a
// scrolling graph: download filled in the accent, upload as a quieter line.
EdgeWidget {
    id: widget

    readonly property bool strip: shape === "strip"
    readonly property bool shown: visible && Window.window !== null && Window.window.visible
    readonly property real padX: strip ? 12 : 13
    readonly property real padY: strip ? 9 : 11
    // Network speeds are counted in decimal megabytes.
    readonly property real megabyte: 1000 * 1000

    function speed(bytes) {
        const value = bytes / megabyte
        return value.toLocaleString(Qt.locale(UI.RegionFormat.numeric), "f", value < 10 ? 1 : 0)
    }

    title: qsTr("Network")
    iconName: "network-speed"
    stripWidth: 200
    implicitHeight: content.height + 2 * padY

    Uses {
        reading: Network
        when: widget.shown
    }

    component Label: Text {
        font.family: UI.Style.fontFamily
        font.pixelSize: 13
        font.features: ({ "tnum": 1 })
        color: UI.Style.ink
        elide: Text.ElideRight
    }

    // The model's arrows, drawn on the 24px icon grid and scaled down as
    // UI.Icon scales its own.
    component Arrow: Item {
        id: arrow

        property bool down

        width: 11
        height: 11

        Shape {
            width: 24
            height: 24
            preferredRendererType: Shape.GeometryRenderer
            transform: Scale {
                xScale: arrow.width / 24
                yScale: arrow.height / 24
            }

            ShapePath {
                strokeColor: UI.Style.inkMuted
                strokeWidth: 2
                fillColor: "transparent"
                capStyle: ShapePath.RoundCap
                joinStyle: ShapePath.RoundJoin

                PathSvg {
                    path: arrow.down ? "M12 5v14M6 13l6 6 6-6" : "M12 19V5M6 11l6-6 6 6"
                }
            }
        }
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

        Row {
            spacing: 14

            Row {
                spacing: 4

                Arrow {
                    anchors.verticalCenter: parent.verticalCenter
                    down: true
                }

                Label {
                    text: widget.speed(Network.down)
                    font.weight: UI.Style.weightMedium
                }
            }

            Row {
                spacing: 4

                Arrow {
                    anchors.verticalCenter: parent.verticalCenter
                    down: false
                }

                Label {
                    text: widget.speed(Network.up)
                    font.weight: UI.Style.weightMedium
                }
            }

            Label {
                text: qsTr("MB/s")
                font.pixelSize: 12
                color: UI.Style.inkMuted
            }
        }

        // Drawn once a second one step wider than the widget, then slid
        // left by that step over the second, so the motion costs the GPU a
        // move and not a repaint each frame.
        Item {
            id: graph

            readonly property real step: width / Math.max(1, Network.downHistory.length - 2)
            // Both lines share a scale that follows the busiest moment of
            // the minute, never under 1 MB/s so an idle line stays low.
            readonly property real ceiling: {
                const down = Network.downHistory
                const up = Network.upHistory
                let peak = widget.megabyte
                for (let i = 0; i < down.length; ++i) {
                    peak = Math.max(peak, down[i])
                }
                for (let i = 0; i < up.length; ++i) {
                    peak = Math.max(peak, up[i])
                }
                return peak * 1.15
            }

            function refresh() {
                canvas.requestPaint()
                if (widget.animate) {
                    slide.restart()
                } else {
                    slide.stop()
                    canvas.x = -step
                }
            }

            width: parent.width
            height: widget.strip ? 26 : 34
            clip: true

            Connections {
                target: Network
                function onChanged() {
                    graph.refresh()
                }
            }

            Connections {
                target: widget
                function onAnimateChanged() {
                    if (!widget.animate) {
                        slide.stop()
                        canvas.x = -graph.step
                    }
                }
            }

            Connections {
                target: UI.Style
                function onAccentChanged() {
                    canvas.requestPaint()
                }
                function onInkMutedChanged() {
                    canvas.requestPaint()
                }
            }

            Canvas {
                id: canvas

                width: graph.width + graph.step
                height: graph.height
                onWidthChanged: requestPaint()
                onPaint: {
                    const ctx = getContext("2d")
                    ctx.reset()
                    const h = height
                    const line = (values, colour, filled) => {
                        if (values.length < 2) {
                            return
                        }
                        ctx.beginPath()
                        for (let i = 0; i < values.length; ++i) {
                            const px = i * graph.step
                            const py = h - 2 - Math.min(1, values[i] / graph.ceiling) * (h - 5)
                            if (i === 0) {
                                ctx.moveTo(px, py)
                            } else {
                                ctx.lineTo(px, py)
                            }
                        }
                        ctx.strokeStyle = colour
                        ctx.lineWidth = Math.max(1.5, h / 22)
                        ctx.lineJoin = "round"
                        ctx.stroke()
                        if (filled) {
                            ctx.lineTo((values.length - 1) * graph.step, h)
                            ctx.lineTo(0, h)
                            ctx.closePath()
                            ctx.globalAlpha = 0.16
                            ctx.fillStyle = colour
                            ctx.fill()
                            ctx.globalAlpha = 1
                        }
                    }
                    line(Network.downHistory, UI.Style.accent, true)
                    line(Network.upHistory, UI.Style.inkMuted, false)
                }
            }

            NumberAnimation {
                id: slide
                target: canvas
                property: "x"
                from: 0
                to: -graph.step
                duration: 1000
            }
        }
    }
}
