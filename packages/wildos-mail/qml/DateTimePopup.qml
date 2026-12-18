import QtQuick
import QtQuick.Layouts
import QtQuick.Templates as T
import WildOS.Mail
import WildOS.UI as UI
import "Formats.js" as Formats

// The small Date and Time card the Snooze and Flag menus open beside them,
// as Outlook has it: two fields and the action, no window over the mail.
// The date field opens the small month inside the card.
ComposePopup {
    id: card

    // The primary button's word: "Snooze", "Flag".
    property string action: qsTr("Save")
    // A flag may be a whole day; a snooze always has a time.
    property bool needsTime: true
    property date day: new Date()
    property int minutes: 9 * 60
    property bool pickingDay: false

    signal chosen(date when, bool allDay)

    readonly property var times: {
        const out = needsTime ? [] : [{ value: -1, text: qsTr("No time") }];
        for (let m = 0; m < 24 * 60; m += 15) {
            out.push({ value: m, text: Formats.time(new Date(2000, 0, 1, Math.floor(m / 60), m % 60)) });
        }
        return out;
    }

    // Opens at x, y in the window (beside the menu it came from), kept on
    // screen.
    function ask(when, timed, atX, atY) {
        const d = when && !isNaN(when.getTime()) ? when : new Date();
        day = new Date(d.getFullYear(), d.getMonth(), d.getDate());
        mini.month = new Date(d.getFullYear(), d.getMonth(), 1);
        minutes = timed ? d.getHours() * 60 + Math.round(d.getMinutes() / 15) * 15 : (needsTime ? 9 * 60 : -1);
        const i = times.findIndex(t => t.value === minutes);
        timeBox.currentIndex = i >= 0 ? i : 0;
        pickingDay = false;
        const host = parent;
        x = Math.max(6, Math.min(atX, host.width - implicitWidth - 6));
        y = Math.max(6, Math.min(atY, host.height - implicitHeight - 6));
        open();
    }

    function accept() {
        const d = day;
        const allDay = minutes < 0;
        const m = Math.max(0, minutes);
        chosen(new Date(d.getFullYear(), d.getMonth(), d.getDate(), Math.floor(m / 60), m % 60), allDay);
        close();
    }

    padding: 14
    closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutside

    contentItem: ColumnLayout {
        implicitWidth: 202
        spacing: 12

        Keys.onReturnPressed: card.accept()
        Keys.onEnterPressed: card.accept()

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 5
            UI.Label {
                text: qsTr("Date")
                size: 13
                color: UI.Style.inkMuted
            }
            UI.Button {
                id: dayButton
                Layout.fillWidth: true
                text: Formats.compactDate(card.day)
                dropDown: true
                focus: true
                onClicked: card.pickingDay = !card.pickingDay
            }
            MiniMonth {
                id: mini
                visible: card.pickingDay
                Layout.fillWidth: true
                showBusy: false
                rangeFrom: card.day
                rangeTo: new Date(card.day.getFullYear(), card.day.getMonth(), card.day.getDate() + 1)
                onPicked: function (d) {
                    card.day = d;
                    card.pickingDay = false;
                    dayButton.forceActiveFocus();
                }
            }
        }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 5
            UI.Label {
                text: qsTr("Time")
                size: 13
                color: UI.Style.inkMuted
            }
            UI.ComboBox {
                id: timeBox
                Layout.fillWidth: true
                model: card.times
                onActivated: function (i) {
                    card.minutes = card.times[i].value;
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 4
            spacing: 8
            Item {
                Layout.fillWidth: true
            }
            UI.Button {
                kind: "primary"
                text: card.action
                onClicked: card.accept()
            }
            UI.Button {
                text: qsTr("Cancel")
                onClicked: card.close()
            }
        }
    }
}
