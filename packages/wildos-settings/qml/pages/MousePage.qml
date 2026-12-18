import QtQuick
import QtQuick.Layouts
import WildOS.Settings
import WildOS.UI as UI

// Mouse, after Windows 11: primary button, pointer speed, double-click
// speed, opening items with one click or two, and scrolling, for every
// mouse at once. The primary button is one
// choice for every mouse and touchpad, there now or plugged in later, so
// it shows with no mouse as well. KWin applies each change straight away.
PageScroll {
    id: page

    // Laptops list pointers that aren't the mouse in hand, such as the
    // touchpad's own mouse node or a keyboard receiver, often before it, so
    // the page reads the first one that has a speed to set.
    readonly property var mouse: {
        const mice = InputDevices.mice;
        return mice.find(m => m.supportsPointerAcceleration === true) || (mice.length > 0 ? mice[0] : null);
    }

    function has(key) {
        return mouse !== null && mouse[key] === true;
    }

    UI.Card {
        Layout.fillWidth: true

        Column {
            width: parent.width

            UI.SettingRow {
                iconName: "mouse"
                title: qsTr("Primary mouse button")

                UI.ComboBox {
                    anchors.verticalCenter: parent.verticalCenter
                    Accessible.name: qsTr("Primary mouse button")
                    model: [{ value: false, text: qsTr("Left") }, { value: true, text: qsTr("Right") }]
                    readonly property var choice: InputDevices.leftHanded
                    currentIndex: model ? model.findIndex(o => o.value === choice) : -1
                    onActivated: index => InputDevices.setLeftHanded(model[index].value)
                }
            }

            UI.SettingRow {
                id: speedRow
                visible: page.has("supportsPointerAcceleration")
                title: qsTr("Mouse pointer speed")
                readonly property real acceleration: page.mouse ? (page.mouse.pointerAcceleration || 0) : 0

                UI.Slider {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 240
                    accessibleName: qsTr("Mouse pointer speed")
                    from: -1
                    to: 1
                    stepSize: 0.1
                    value: speedRow.acceleration
                    onMoved: InputDevices.setPointerSpeed(Math.round(value * 10) / 10)
                }
            }

            UI.SettingRow {
                visible: page.has("supportsPointerAccelerationProfileAdaptive")
                title: qsTr("Enhance pointer precision")
                description: qsTr("The pointer moves further when you move the mouse quickly")
                status: (page.mouse !== null && page.mouse.pointerAccelerationProfileAdaptive === true) ? qsTr("On") : qsTr("Off")

                UI.Toggle {
                    anchors.verticalCenter: parent.verticalCenter
                    checked: page.mouse !== null && page.mouse.pointerAccelerationProfileAdaptive === true
                    Accessible.name: qsTr("Enhance pointer precision")
                    onToggled: {
                        InputDevices.set("mouse", "pointerAccelerationProfileAdaptive", checked);
                        InputDevices.set("mouse", "pointerAccelerationProfileFlat", !checked);
                    }
                }
            }

            // Windows' slider runs from slow on the left to fast on the
            // right, so it holds the reverse of the time allowed.
            UI.SettingRow {
                title: qsTr("Double-click speed")
                description: qsTr("How quickly two clicks must follow each other to count as a double-click")

                UI.Slider {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 240
                    accessibleName: qsTr("Double-click speed")
                    from: 200
                    to: 900
                    stepSize: 50
                    value: 1100 - InputDevices.doubleClickInterval
                    onMoved: InputDevices.setDoubleClickInterval(1100 - value)
                }
            }
        }
    }

    // Click items as follows, from Windows' Folder Options. It is shown
    // without a mouse too, as touchpad clicks follow it. Files has the same
    // choice in its More menu.
    SectionTitle {
        Layout.fillWidth: true
        text: qsTr("Files and folders")
    }

    UI.Card {
        Layout.fillWidth: true

        Column {
            width: parent.width

            UI.SettingRow {
                iconName: "pointer"
                title: qsTr("Click items as follows")
                description: qsTr("For Files, the desktop and the open and save windows of every app")

                UI.ComboBox {
                    anchors.verticalCenter: parent.verticalCenter
                    Accessible.name: qsTr("Click items as follows")
                    model: [{ value: false, text: qsTr("Double-click to open an item") }, { value: true, text: qsTr("Single-click to open an item") }]
                    readonly property var choice: InputDevices.singleClick
                    currentIndex: model ? model.findIndex(o => o.value === choice) : -1
                    onActivated: index => InputDevices.setSingleClick(model[index].value)
                }
            }

            UI.SettingRow {
                visible: InputDevices.singleClick
                title: qsTr("Underline icon titles")

                UI.ComboBox {
                    anchors.verticalCenter: parent.verticalCenter
                    Accessible.name: qsTr("Underline icon titles")
                    model: [{ value: "hover", text: qsTr("Only when I point at them") }, { value: "always", text: qsTr("Always") }]
                    readonly property var choice: InputDevices.underlineTitles
                    currentIndex: model ? model.findIndex(o => o.value === choice) : -1
                    onActivated: index => InputDevices.setUnderlineTitles(model[index].value)
                }
            }
        }
    }

    StatusCard {
        visible: page.mouse === null
        iconName: "mouse"
        warning: true
        title: qsTr("No mouse found")
        description: qsTr("Plug in a mouse, or pair one in Bluetooth, and its settings appear here.")
    }

    ColumnLayout {
        Layout.fillWidth: true
        visible: page.mouse !== null
        spacing: 10

        SectionTitle {
            text: qsTr("Scrolling")
        }

        UI.Card {
            Layout.fillWidth: true

            Column {
                width: parent.width

                UI.SettingRow {
                    id: scrollRow
                    title: qsTr("Lines to scroll at a time")
                    readonly property real factor: page.mouse ? (page.mouse.scrollFactor || 1) : 1
                    status: Math.round(factor * 3) === 1 ? qsTr("1 line") : qsTr("%1 lines").arg(Math.round(factor * 3))

                    UI.Slider {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 240
                        accessibleName: qsTr("Lines to scroll at a time")
                        from: 1
                        to: 15
                        stepSize: 1
                        value: Math.round(scrollRow.factor * 3)
                        onMoved: InputDevices.set("mouse", "scrollFactor", value / 3)
                    }
                }

                UI.SettingRow {
                    visible: page.has("supportsNaturalScroll")
                    title: qsTr("Reverse scrolling direction")
                    description: qsTr("Content moves the way your finger does, as on a phone")
                    status: (page.mouse !== null && page.mouse.naturalScroll === true) ? qsTr("On") : qsTr("Off")

                    UI.Toggle {
                        anchors.verticalCenter: parent.verticalCenter
                        checked: page.mouse !== null && page.mouse.naturalScroll === true
                        Accessible.name: qsTr("Reverse scrolling direction")
                        onToggled: InputDevices.set("mouse", "naturalScroll", checked)
                    }
                }
            }
        }
    }

    UI.Card {
        Layout.fillWidth: true

        Column {
            width: parent.width

            UI.SettingRow {
                visible: Pages.exists("touchpad") && InputDevices.touchpads.length > 0
                iconName: "touchpad"
                title: qsTr("Touchpad")
                description: qsTr("Taps, scrolling and gestures")
                chevron: true
                onClicked: Navigator.open("touchpad")
            }
        }
    }
}
