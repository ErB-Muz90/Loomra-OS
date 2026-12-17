import QtQuick
import QtQuick.Layouts
import QtQuick.Templates as T
import WildOS.Settings
import WildOS.UI as UI

// The performance overlay's own card on the Steam and games page: the
// switch, then how it looks when a game starts (detail, corner,
// transparency, frame rate cap) and the keys that change it in a game.
// MangoHud draws it; Compat32 writes its settings to ~/.config/MangoHud and
// settings-game-overlay puts it in Steam: the Flatpak layer for Steam from
// Flathub, Debian's mangohud (64-bit and 32-bit) for Valve's Steam package,
// started through steam-overlay as MangoHud's own command would. It needs
// 32-bit apps on, as Steam does.
ColumnLayout {
    id: section

    readonly property bool usable: Compat32.enabled && !Compat32.locked
    readonly property bool on: overlayToggle.checked && Compat32.overlay

    Layout.fillWidth: true
    spacing: 10
    visible: Compat32.available && usable

    SectionTitle {
        text: qsTr("Performance overlay")
    }

    UI.Card {
        Layout.fillWidth: true

        Column {
            width: parent.width

            UI.SettingRow {
                iconName: "games"
                minHeight: 64
                title: qsTr("Show a performance overlay in games")
                description: Compat32.overlayBusy
                    ? (Compat32.overlay ? qsTr("Turning it off…") : qsTr("Downloading the overlay…"))
                    : !Compat32.steamInstalled && !Compat32.steamDeb && !Compat32.overlay
                    ? qsTr("Frame rate, frame time, and processor and graphics readings, in Vulkan and Proton games. Install Steam first: find it in the Store, which takes you to Valve's download. This switch works as soon as Steam is installed.")
                    : qsTr("Frame rate, frame time, and processor and graphics readings, in Vulkan and Proton games.")
                status: overlayToggle.checked ? qsTr("On") : qsTr("Off")

                UI.Toggle {
                    id: overlayToggle
                    anchors.verticalCenter: parent.verticalCenter
                    checked: Compat32.overlay
                    enabled: !Compat32.overlayBusy && (Compat32.steamInstalled || Compat32.steamDeb || Compat32.overlay)
                    Accessible.name: qsTr("Show a performance overlay in games")
                    onToggled: {
                        overlayError.text = "";
                        Compat32.setOverlay(checked);
                    }
                }
            }

            UI.SettingRow {
                visible: section.on
                title: qsTr("Detail")
                description: qsTr("How much the overlay shows when a game starts.")
                leading: Item { width: 20; height: 1 }

                UI.ComboBox {
                    anchors.verticalCenter: parent.verticalCenter
                    accessibleName: qsTr("Detail")
                    model: [
                        { value: 1, text: qsTr("Frame rate") },
                        { value: 2, text: qsTr("Bar") },
                        { value: 3, text: qsTr("Standard") },
                        { value: 4, text: qsTr("Detailed") }
                    ]
                    textRole: "text"
                    currentIndex: model.findIndex(o => o.value === Compat32.overlayLevel)
                    onActivated: index => Compat32.setOverlayLevel(model[index].value)
                }
            }

            UI.SettingRow {
                visible: section.on
                title: qsTr("Corner")
                description: qsTr("Where it sits on screen.")
                leading: Item { width: 20; height: 1 }

                // The screen's four corners as four squares, the one in use lit.
                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    implicitWidth: cornerPicker.implicitWidth
                    implicitHeight: cornerPicker.implicitHeight
                    radius: UI.Style.radiusXs
                    color: UI.Style.surfaceControl
                    Accessible.role: Accessible.Grouping
                    Accessible.name: qsTr("Corner")

                    Grid {
                        id: cornerPicker
                        columns: 2
                        spacing: 3
                        padding: 5

                        Repeater {
                            model: [
                                { value: "top-left", text: qsTr("Top left") },
                                { value: "top-right", text: qsTr("Top right") },
                                { value: "bottom-left", text: qsTr("Bottom left") },
                                { value: "bottom-right", text: qsTr("Bottom right") }
                            ]

                            T.AbstractButton {
                                id: cornerButton
                                required property var modelData
                                readonly property bool current: Compat32.overlayCorner === modelData.value

                                implicitWidth: 26
                                implicitHeight: 18
                                focusPolicy: Qt.StrongFocus
                                Accessible.role: Accessible.RadioButton
                                Accessible.name: modelData.text
                                Accessible.checked: current
                                onClicked: Compat32.setOverlayCorner(modelData.value)

                                background: Rectangle {
                                    radius: 3
                                    color: cornerButton.current ? UI.Style.accent
                                        : cornerButton.hovered ? UI.Style.surfacePressed : UI.Style.surfaceTrack
                                }

                                UI.FocusRing {
                                    visible: cornerButton.visualFocus
                                    targetRadius: 3
                                }

                                UI.Tooltip {
                                    text: cornerButton.modelData.text
                                    visible: cornerButton.hovered
                                }
                            }
                        }
                    }
                }
            }

            UI.SettingRow {
                id: transparencyRow
                visible: section.on
                title: qsTr("Transparency")
                description: qsTr("How much of the game shows through the panel.")
                status: qsTr("%1%").arg(transparencySlider.value)
                leading: Item { width: 20; height: 1 }

                UI.Slider {
                    id: transparencySlider
                    anchors.verticalCenter: parent.verticalCenter
                    width: 170
                    accessibleName: qsTr("Transparency")
                    from: 0
                    to: 80
                    stepSize: 5
                    value: Compat32.overlayTransparency
                    onMoved: Compat32.setOverlayTransparency(Math.round(value))
                }
            }

            UI.SettingRow {
                visible: section.on
                title: qsTr("Frame rate cap")
                description: qsTr("Holds games at this rate to keep the PC cooler and quieter.")
                leading: Item { width: 20; height: 1 }

                UI.ComboBox {
                    anchors.verticalCenter: parent.verticalCenter
                    accessibleName: qsTr("Frame rate cap")
                    model: {
                        const rates = [30, 60, 90, 120, 144];
                        // The screen's own rate too, when it isn't one of these.
                        const screenRate = Math.round(Screen.refreshRate || 0);
                        if (screenRate > 0 && rates.indexOf(screenRate) < 0) {
                            rates.push(screenRate);
                            rates.sort((a, b) => a - b);
                        }
                        const chosen = Compat32.overlayCap;
                        if (chosen > 0 && rates.indexOf(chosen) < 0) {
                            rates.push(chosen);
                            rates.sort((a, b) => a - b);
                        }
                        return [{ value: 0, text: qsTr("Off") }].concat(rates.map(r => ({ value: r, text: qsTr("%1 FPS").arg(r) })));
                    }
                    textRole: "text"
                    currentIndex: model.findIndex(o => o.value === Compat32.overlayCap)
                    onActivated: index => Compat32.setOverlayCap(model[index].value)
                }
            }

            UI.SettingRow {
                visible: section.on
                title: qsTr("Keys")
                description: qsTr("Change the overlay without leaving the game.")
                leading: Item { width: 20; height: 1 }

                UI.Button {
                    id: keysButton
                    anchors.verticalCenter: parent.verticalCenter
                    iconName: "keyboard"
                    text: qsTr("Show keys")
                    Accessible.description: keyList.map(k => k.text + ", " + k.keys.join(qsTr(" plus "))).join(". ")

                    // MangoHud's own keys, which its guides use too.
                    readonly property var keyList: [
                        { text: qsTr("Show or hide the overlay"), keys: [qsTr("Right Shift"), "F12"] },
                        { text: qsTr("Move it to another corner"), keys: [qsTr("Right Shift"), "F11"] },
                        { text: qsTr("Switch between detail levels"), keys: [qsTr("Right Shift"), "F10"] },
                        { text: qsTr("Turn the frame rate cap on or off"), keys: [qsTr("Left Shift"), "F1"] },
                        { text: qsTr("Start or stop logging to a file"), keys: [qsTr("Left Shift"), "F2"] },
                        { text: qsTr("Reload the settings"), keys: [qsTr("Left Shift"), "F4"] }
                    ]

                    // Opens straight away on hover or focus, so nobody has to
                    // look the keys up, and stays while the pointer is on it.
                    UI.Tooltip {
                        id: keysTip
                        visible: keysButton.hovered || keysButton.activeFocus
                        delay: 0
                        timeout: -1
                        side: "below"
                        x: keysButton.width - width
                        leftPadding: 16
                        rightPadding: 16
                        topPadding: 14
                        bottomPadding: 14
                        implicitWidth: contentItem.implicitWidth + leftPadding + rightPadding

                        contentItem: ColumnLayout {
                            spacing: 6

                            UI.Label {
                                text: qsTr("While a game is running")
                                size: 12
                                color: UI.Style.inkMuted
                            }

                            GridLayout {
                                columns: 2
                                columnSpacing: 22
                                rowSpacing: 6

                                Repeater {
                                    model: keysButton.keyList.length * 2

                                    Loader {
                                        required property int index
                                        readonly property var entry: keysButton.keyList[Math.floor(index / 2)]
                                        Layout.alignment: index % 2 ? Qt.AlignRight | Qt.AlignVCenter : Qt.AlignLeft | Qt.AlignVCenter
                                        sourceComponent: index % 2 ? keysComponent : nameComponent
                                    }
                                }
                            }
                        }
                    }

                    Component {
                        id: nameComponent
                        UI.Label {
                            text: parent ? parent.entry.text : ""
                            size: 13
                        }
                    }

                    Component {
                        id: keysComponent
                        UI.ShortcutKeys {
                            keys: parent ? parent.entry.keys : []
                        }
                    }
                }
            }
        }

        Connections {
            target: Compat32
            // Stays where it was flipped while the layer downloads.
            function onChanged() {
                if (!Compat32.overlayBusy) {
                    overlayToggle.checked = Compat32.overlay;
                }
            }
            function onFailed(message) { overlayError.text = message }
        }
    }

    UI.Label {
        id: overlayError
        visible: text.length > 0
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        size: 13
        color: UI.Style.warning
    }
}
