import QtQuick
import QtQuick.Layouts
import QtQuick.Templates as T
import WildOS.Settings
import WildOS.UI as UI

// The voice that reads aloud, as Windows 11 picks Narrator's voice: the
// voices for one language, each with a sample to play, and a speed. What
// is picked here is what every app speaking through Speech Dispatcher uses
// (web pages, the screen reader, Read aloud) in that language. The voices
// come from wildos-speech: natural ones where Kokoro speaks the language,
// eSpeak NG's standard ones everywhere else.
PageScroll {
    id: page

    property string language: Speech.languages.length > 0 ? Speech.languages[0].value : ""
    readonly property var shownVoices: Speech.voices.filter(v => v.group === page.language)
    readonly property bool naturalLanguage: shownVoices.some(v => v.natural)

    function genderText(gender) {
        return gender === "male" ? qsTr("Male voice") : gender === "female" ? qsTr("Female voice") : "";
    }

    function speedText(rate) {
        if (rate === 0) {
            return qsTr("Normal");
        }
        //: Speaking speed as a multiple of normal, such as 1.5×
        return qsTr("%1×").arg(Number(Math.pow(2, rate / 100)).toLocaleString(Qt.locale(), "f", 1));
    }

    Component.onCompleted: Speech.refresh()

    UI.Label {
        Layout.fillWidth: true
        text: qsTr("Choose the voice that reads aloud to you in web pages, the screen reader and other apps.")
        color: UI.Style.inkMuted
        wrapMode: Text.Wrap
        elide: Text.ElideNone
    }

    StatusCard {
        Layout.fillWidth: true
        visible: Speech.loaded && Speech.available && !Speech.ready && page.naturalLanguage
        iconName: "download"
        title: qsTr("Natural voices are still downloading")
        description: qsTr("Until they're ready, a robotic voice reads aloud instead. Your choice here is used as soon as they arrive.")
    }

    StatusCard {
        Layout.fillWidth: true
        visible: Speech.loaded && !Speech.available
        iconName: "sound-off"
        warning: true
        title: qsTr("No natural voices on this computer")
        description: qsTr("Loomra OS's voices aren't installed, so a robotic voice reads aloud.")
    }

    ColumnLayout {
        Layout.fillWidth: true
        visible: Speech.available
        spacing: 10

        SectionTitle {
            text: qsTr("Speed")
        }

        UI.Card {
            Layout.fillWidth: true

            Column {
                width: parent.width

                UI.SettingRow {
                    title: qsTr("Speaking speed")
                    description: qsTr("Apps that have their own speed go faster or slower with it too")
                    status: page.speedText(Math.round(speed.value))

                    UI.Slider {
                        id: speed
                        anchors.verticalCenter: parent.verticalCenter
                        implicitWidth: 160
                        implicitHeight: 20
                        flat: true
                        from: -100
                        to: 100
                        stepSize: 10
                        snapMode: T.Slider.SnapAlways
                        value: Speech.rate
                        accessibleName: qsTr("Speaking speed")
                        Accessible.description: page.speedText(Math.round(value))
                        // Saved once the slider settles, not at every step.
                        onMoved: speedApply.restart()

                        Timer {
                            id: speedApply
                            interval: 250
                            onTriggered: {
                                if (speed.pressed) {
                                    restart();
                                    return;
                                }
                                Speech.setRate(Math.round(speed.value));
                                speed.value = Qt.binding(() => Speech.rate);
                            }
                        }
                    }
                }
            }
        }
    }

    ColumnLayout {
        Layout.fillWidth: true
        visible: Speech.available
        spacing: 10

        RowLayout {
            Layout.fillWidth: true
            spacing: 12

            SectionTitle {
                Layout.fillWidth: true
                text: qsTr("Voices")
            }

            UI.ComboBox {
                visible: Speech.languages.length > 1
                model: Speech.languages
                currentIndex: model.findIndex(o => o.value === page.language)
                accessibleName: qsTr("Language")
                onActivated: index => page.language = model[index].value
            }
        }

        UI.Label {
            Layout.fillWidth: true
            visible: !page.naturalLanguage && page.shownVoices.length > 0
            text: qsTr("There are no natural voices for this language yet, so it's read in a standard voice.")
            size: 13
            color: UI.Style.inkMuted
            wrapMode: Text.Wrap
            elide: Text.ElideNone
        }

        UI.Card {
            Layout.fillWidth: true

            Column {
                width: parent.width

                Repeater {
                    model: page.shownVoices

                    UI.SettingRow {
                        id: row
                        required property var modelData
                        readonly property bool picked: Speech.chosen[row.modelData.group] === row.modelData.name
                        readonly property string spokenName: modelData.natural ? modelData.label : modelData.label + ", " + description

                        minHeight: 52
                        title: modelData.label
                        description: page.genderText(modelData.gender)

                        leading: UI.RadioButton {
                            anchors.verticalCenter: parent.verticalCenter
                            checked: row.picked
                            Accessible.name: row.spokenName
                            onToggled: Speech.setVoice(row.modelData.group, row.modelData.name)
                        }

                        UI.Button {
                            anchors.verticalCenter: parent.verticalCenter
                            text: qsTr("Play sample")
                            iconName: "play"
                            size: "small"
                            Accessible.name: qsTr("Play a sample of %1").arg(row.spokenName)
                            onClicked: Speech.play(row.modelData.name)
                        }
                    }
                }
            }
        }
    }
}
