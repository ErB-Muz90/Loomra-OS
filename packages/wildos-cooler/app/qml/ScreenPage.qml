import QtQuick
import WildOS.Cooler
import WildOS.UI as UI

// The Screen page (10.9, and 10.14 in the Overclock theme): the cooler with
// the chosen face on it, large and moving, the faces to choose from in
// three groups (the ten bold ones, the person's own pictures, the twelve
// classic ones), and the screen's settings. Choosing a face sends it to the
// cooler at once. Every colour of the page is the theme's, so it follows
// whichever theme is on.
Page {
    id: page

    title: qsTr("Screen")

    signal message(string text)

    // The ready-made ring colours. Theme follows the Loomra OS accent.
    readonly property var blends: [
        { name: qsTr("Dawn"), from: "#7fd0ff", to: "#8d7df0" },
        { name: qsTr("Dusk"), from: "#8d7df0", to: "#f08fb0" },
        { name: qsTr("Ember"), from: "#ffb454", to: "#ff6b8a" },
        { name: qsTr("Moss"), from: "#8fe39a", to: "#46c2d8" },
        { name: qsTr("White"), from: "#ffffff", to: "#ffffff" },
        { name: qsTr("Theme"), theme: true }
    ]
    readonly property bool onPicture: Format.isPicture(CoolerApp.face)

    Connections {
        target: CoolerApp
        function onPictureProblem(text) {
            page.message(text);
        }
    }

    // The left column keeps the board's 372px while the faces have room
    // beside it; in a narrower window the faces go under it.
    readonly property bool wide: innerWidth >= 372 + 22 + 560

    // One clock for every face on the page, stepped as often as the
    // cooler's own screen takes a frame (about 13 a second). Only the large
    // preview and a face under the pointer follow it.
    property real clock: 0
    property double clockStart: 0

    Timer {
        interval: 77
        repeat: true
        running: CoolerApp.facesAvailable && page.visible && Qt.application.state === Qt.ApplicationActive
        onRunningChanged: if (running) page.clockStart = Date.now() - page.clock * 1000
        onTriggered: page.clock = (Date.now() - page.clockStart) / 1000
    }

    Item {
        width: parent.width
        height: page.wide ? Math.max(left.height, right.height) : left.height + 14 + right.height

        Column {
            id: left
            width: page.wide ? 372 : parent.width
            spacing: 14

            UI.Card {
                width: parent.width
                radius: UI.Style.radiusPanel
                clipContent: false
                padding: 1

                contentItem: Item {
                    implicitHeight: 22 + 308 + 14 + caption.height + 18

                    Bezel {
                        y: 22
                        anchors.horizontalCenter: parent.horizontalCenter
                        size: 308
                        faceId: CoolerApp.face
                        time: page.clock
                    }

                    Column {
                        id: caption
                        y: 22 + 308 + 14
                        width: parent.width
                        spacing: 2

                        Words {
                            width: parent.width
                            horizontalAlignment: Text.AlignHCenter
                            text: Format.faceName(CoolerApp.face)
                            size: 16
                            font.weight: UI.Style.weightBold
                        }

                        Words {
                            width: parent.width
                            horizontalAlignment: Text.AlignHCenter
                            text: qsTr("On the cooler now, with live readings")
                            size: 12.5
                            color: UI.Style.inkMuted
                        }
                    }
                }
            }

            UI.Card {
                width: parent.width
                radius: UI.Style.radiusPanel
                clipContent: false
                padding: 1

                contentItem: Column {
                    OptionRow {
                        iconName: "brightness"
                        title: qsTr("Brightness")

                        UI.Slider {
                            width: 150
                            flat: true
                            value: CoolerApp.brightness
                            onMoved: CoolerApp.brightness = Math.round(value)
                        }
                    }

                    OptionRow {
                        iconName: "rotate"
                        title: qsTr("Rotate")

                        Segmented {
                            accessibleName: qsTr("Rotate")
                            options: [
                                { value: 0, text: qsTr("0°") },
                                { value: 90, text: qsTr("90°") },
                                { value: 180, text: qsTr("180°") },
                                { value: 270, text: qsTr("270°") }
                            ]
                            value: CoolerApp.rotation
                            onChosen: value => CoolerApp.rotation = value
                        }
                    }

                    OptionRow {
                        iconName: "cpu"
                        title: qsTr("Temperature")
                        // Without a graphics card temperature the GPU's number
                        // stays off, so say why rather than seem to ignore the choice.
                        description: CoolerApp.temperature !== "cpu" && CoolerApp.gpuTemperature < 0
                                     ? qsTr("No GPU temperature found on this PC")
                                     : CoolerApp.temperature === "both" ? qsTr("Side by side, Last minute and Pulse take turns") : ""

                        Segmented {
                            accessibleName: qsTr("Temperature")
                            options: [
                                { value: "cpu", text: qsTr("CPU") },
                                { value: "gpu", text: qsTr("GPU") },
                                { value: "both", text: qsTr("Both") }
                            ]
                            value: CoolerApp.temperature
                            onChosen: value => CoolerApp.temperature = value
                        }
                    }
                }
            }

            UI.Card {
                visible: page.onPicture
                width: parent.width
                radius: UI.Style.radiusPanel
                clipContent: false
                padding: 1

                contentItem: Column {
                    OptionRow {
                        iconName: "image"
                        title: qsTr("Picture")
                        stacked: width < 400

                        Segmented {
                            accessibleName: qsTr("Picture")
                            options: [
                                { value: "fill", text: qsTr("Fill the screen") },
                                { value: "fit", text: qsTr("Show it all") }
                            ]
                            value: CoolerApp.pictureFit
                            onChosen: value => CoolerApp.pictureFit = value
                        }
                    }

                    OptionRow {
                        iconName: "thermometer"
                        title: qsTr("Reading on top")
                        stacked: width < 420

                        Segmented {
                            accessibleName: qsTr("Reading on top")
                            options: [
                                { value: "none", text: qsTr("None") },
                                { value: "one", text: qsTr("One") },
                                { value: "both", text: qsTr("CPU and GPU") }
                            ]
                            value: CoolerApp.pictureReading
                            onChosen: value => CoolerApp.pictureReading = value
                        }
                    }

                    OptionRow {
                        iconName: "moon"
                        title: qsTr("Dim the picture")
                        description: qsTr("Makes the reading easier to see")

                        UI.Toggle {
                            checked: CoolerApp.pictureDim
                            onToggled: CoolerApp.pictureDim = checked
                        }
                    }
                }
            }

            UI.Card {
                width: parent.width
                radius: UI.Style.radiusPanel
                clipContent: false
                padding: 1

                contentItem: Column {
                    OptionRow {
                        iconName: "palette"
                        title: qsTr("Ring colour")
                        description: qsTr("Two colours blend along the ring")
                        stacked: true

                        Row {
                            spacing: 10

                            Repeater {
                                model: page.blends

                                RingSwatch {
                                    required property var modelData
                                    text: modelData.name
                                    from: modelData.theme ? UI.Style.accent : modelData.from
                                    to: modelData.theme ? UI.Style.accent : modelData.to
                                    selected: modelData.theme ? CoolerApp.ringTheme
                                        : !CoolerApp.ringTheme && Qt.colorEqual(CoolerApp.ringFrom, modelData.from)
                                          && Qt.colorEqual(CoolerApp.ringTo, modelData.to)
                                    onClicked: {
                                        if (modelData.theme) {
                                            CoolerApp.ringTheme = true;
                                        } else {
                                            CoolerApp.setRing(modelData.from, modelData.to);
                                        }
                                    }
                                }
                            }
                        }
                    }

                    OptionRow {
                        iconName: "palette"
                        title: qsTr("Your own")

                        ColourButton {
                            text: qsTr("From")
                            colour: CoolerApp.ringTheme ? UI.Style.accent : CoolerApp.ringFrom
                            onPicked: colour => CoolerApp.ringFrom = colour
                        }

                        Item {
                            width: 14
                            height: 1
                        }

                        ColourButton {
                            text: qsTr("To")
                            colour: CoolerApp.ringTheme ? UI.Style.accent : CoolerApp.ringTo
                            onPicked: colour => CoolerApp.ringTo = colour
                        }
                    }

                    OptionRow {
                        iconName: "flame"
                        title: qsTr("Turn red when hot")
                        description: qsTr("From 80 degrees, whatever colour is set")

                        UI.Toggle {
                            checked: CoolerApp.turnRedWhenHot
                            onToggled: CoolerApp.turnRedWhenHot = checked
                        }
                    }
                }
            }
        }

        Column {
            id: right
            x: page.wide ? left.width + 22 : 0
            y: page.wide ? 0 : left.height + 14
            width: parent.width - x
            spacing: 12

            FaceSection {
                width: parent.width
                title: qsTr("Bold")
                hint: qsTr("Click one to send it to the cooler")
            }

            FaceGrid {
                width: parent.width
                faces: Format.bold
                clock: page.clock
            }

            FaceSection {
                width: parent.width
                title: qsTr("Your own")
                hint: qsTr("GIF, PNG, JPG or WebP")
            }

            Grid {
                id: own
                width: parent.width
                columns: width >= 600 ? 6 : width >= 400 ? 4 : 3
                spacing: 4
                readonly property real tileWidth: (width - (columns - 1) * spacing) / columns

                Repeater {
                    model: CoolerApp.pictures

                    PictureTile {
                        required property var modelData
                        width: own.tileWidth
                        text: modelData.name
                        faceId: modelData.id
                        current: CoolerApp.face === modelData.id
                        clock: page.clock
                        onClicked: CoolerApp.face = modelData.id
                        onRemoveClicked: CoolerApp.removePicture(modelData.id)
                    }
                }

                AddPictureTile {
                    width: own.tileWidth
                }
            }

            FaceSection {
                width: parent.width
                title: qsTr("Classic")
            }

            FaceGrid {
                width: parent.width
                faces: Format.classic
                clock: page.clock
                tileSize: 72
            }

            UI.Card {
                width: parent.width
                radius: UI.Style.radiusPanel
                clipContent: false
                padding: 1

                contentItem: Column {
                    OptionRow {
                        iconName: "mark"
                        title: qsTr("Show the Loomra OS mark")
                        description: qsTr("A small W on the face")

                        UI.Toggle {
                            checked: CoolerApp.showMark
                            onToggled: CoolerApp.showMark = checked
                        }
                    }

                    OptionRow {
                        iconName: "palette"
                        title: qsTr("Use my theme colours")
                        description: qsTr("Classic faces change when you change theme")

                        UI.Toggle {
                            checked: CoolerApp.themeColours
                            onToggled: CoolerApp.themeColours = checked
                        }
                    }

                    OptionRow {
                        iconName: "moon"
                        title: qsTr("Dim when the PC is idle")
                        description: qsTr("After ten minutes, to protect the screen")

                        UI.Toggle {
                            checked: CoolerApp.dimWhenIdle
                            onToggled: CoolerApp.dimWhenIdle = checked
                        }
                    }

                    OptionRow {
                        iconName: "warning"
                        title: qsTr("Switch to the red warning when")
                        description: qsTr("Overrides the face you chose until it cools")
                        stacked: width < 690

                        UI.ComboBox {
                            id: liquidLimit
                            width: 176
                            height: 32
                            accessibleName: qsTr("Switch to the red warning when the liquid is above")
                            model: [45, 50, 55, 60].map(t => ({ value: t, text: qsTr("Liquid is above %1").arg(Format.degrees(t)) }))
                            currentIndex: model.findIndex(o => o.value === CoolerApp.warnLiquidAbove)
                            onActivated: CoolerApp.warnLiquidAbove = currentValue
                        }

                        Item {
                            width: 18
                            height: 1
                        }

                        UI.ComboBox {
                            width: 196
                            height: 32
                            accessibleName: qsTr("Switch to the red warning when the CPU is at its limit for")
                            model: [
                                { value: 10, text: qsTr("CPU at its limit for 10 s") },
                                { value: 30, text: qsTr("CPU at its limit for 30 s") },
                                { value: 60, text: qsTr("CPU at its limit for 1 min") },
                                { value: 120, text: qsTr("CPU at its limit for 2 min") }
                            ]
                            currentIndex: model.findIndex(o => o.value === CoolerApp.warnCpuLimitSeconds)
                            onActivated: CoolerApp.warnCpuLimitSeconds = currentValue
                        }
                    }
                }
            }
        }
    }
}
