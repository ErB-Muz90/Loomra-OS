pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import QtQuick.Templates as T
import WildOS.Files
import WildOS.UI as UI

// The bottom of the window while Rewind's timeline is open: the timeline,
// a stop for every saved version with now at the right, and what putting
// the picked item back would do.
Rectangle {
    id: dock

    required property var timeline
    // The picked row in the list, -1 for none.
    property int current: -1
    readonly property bool atNow: timeline.position >= timeline.moments.length - 1
    readonly property var picked: current >= 0 ? timeline.entries[current] ?? null : null
    readonly property var moment: timeline.moments[timeline.position] ?? ({})
    readonly property bool canCopy: !atNow && picked !== null
    readonly property bool canPutBack: canCopy && picked.status !== "same" && (!picked.dir || picked.status === "deleted")
    signal putBack()
    signal putBackCopy()

    implicitHeight: column.implicitHeight + 20
    color: Metrics.navBar

    Rectangle {
        width: parent.width
        height: 1
        color: Metrics.rule
    }

    function hint() {
        if (atNow) {
            return qsTr("Drag the timeline back to see earlier versions.");
        }
        if (picked === null) {
            return qsTr("Pick a file to put it back.");
        }
        const when = (moment.label ?? "").toLowerCase();
        if (picked.status === "deleted") {
            return qsTr("%1 comes back to this folder.").arg(picked.shownName);
        }
        if (picked.status === "same") {
            return qsTr("%1 is the same now as it was then.").arg(picked.shownName);
        }
        if (picked.dir) {
            return qsTr("%1 can come back as a copy from %2.").arg(picked.shownName).arg(when);
        }
        return Rewind.onThisPc ? qsTr("%1 goes back to how it was %2. Today's version is kept in Rewind.").arg(picked.shownName).arg(when)
                               : qsTr("%1 goes back to how it was %2. Today's version goes to the Recycle Bin.").arg(picked.shownName).arg(when);
    }

    // Which stops are named under the line: each new name, as long as it
    // has room from the one before.
    function ticks(width) {
        const moments = timeline.moments;
        const out = [];
        const last = moments.length - 1;
        let lastX = -1000;
        for (let i = 0; i <= last; ++i) {
            const x = last > 0 ? i / last * width : width;
            const text = moments[i].tick;
            if (text.length > 0 && (x - lastX > 90 || i === last)) {
                if (i === last && x - lastX < 90 && out.length > 0) {
                    out.pop();
                }
                out.push({ x: x, text: text });
                lastX = x;
            }
        }
        return out;
    }

    ColumnLayout {
        id: column
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.topMargin: 10
        anchors.leftMargin: 20
        anchors.rightMargin: 20
        spacing: 6

        UI.Slider {
            id: slider
            Layout.fillWidth: true
            from: 0
            to: Math.max(0, dock.timeline.moments.length - 1)
            stepSize: 1
            snapMode: T.Slider.SnapAlways
            enabled: dock.timeline.moments.length > 1
            value: dock.timeline.position
            accessibleName: qsTr("Timeline")
            onMoved: dock.timeline.position = Math.round(value)
        }

        Item {
            id: tickRow
            Layout.fillWidth: true
            Layout.leftMargin: slider.leftPadding
            Layout.rightMargin: slider.rightPadding
            implicitHeight: 16

            Repeater {
                model: dock.ticks(tickRow.width)

                UI.Label {
                    required property var modelData
                    x: Math.max(0, Math.min(tickRow.width - width, modelData.x - width / 2))
                    text: modelData.text
                    size: 11
                    color: UI.Style.inkMuted
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 4
            spacing: 10

            UI.Label {
                Layout.fillWidth: true
                text: dock.hint()
                color: UI.Style.inkMuted
                elide: Text.ElideRight
            }

            UI.Button {
                text: qsTr("Put back as a copy")
                enabled: dock.canCopy
                onClicked: dock.putBackCopy()
            }

            UI.Button {
                kind: "primary"
                text: qsTr("Put back")
                enabled: dock.canPutBack
                onClicked: dock.putBack()
            }
        }
    }
}
