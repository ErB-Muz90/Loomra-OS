pragma ComponentBehavior: Bound

import QtQuick
import WildOS.Files
import WildOS.UI as UI

// The Preview pane (View > Show > Preview pane, Alt+P): the selected
// file's own content beside the files, as File Explorer shows it.
Item {
    id: pane

    required property var folder
    readonly property int chosen: folder && folder.selectionRevision >= 0 ? folder.selectedCount : 0
    readonly property url wanted: chosen === 1 ? folder.selectedUrls()[0] : ""
    property url shown
    property bool picture: false

    // Arrowing down a folder of documents passes over most of them; the
    // preview waits until the selection rests, so LibreOffice and the
    // media player are not started for each one on the way.
    onWantedChanged: settle.restart()

    Timer {
        id: settle
        interval: 150
        onTriggered: {
            const f = pane.folder;
            const row = f && pane.wanted.toString().length > 0 ? f.rowForUrl(pane.wanted) : -1;
            const known = row >= 0 && pane.wanted.toString().startsWith("file:") && area.showsAsPicture(f.mimeAt(row));
            // The same order as Quick Look, so the old item is never taken
            // for a picture or the new one for a file.
            if (known) {
                pane.shown = pane.wanted;
                pane.picture = true;
            } else {
                pane.picture = false;
                pane.shown = pane.wanted;
            }
        }
    }

    ItemInfo {
        id: info
        urls: pane.shown.toString().length > 0 ? [pane.shown] : []
    }

    Rectangle {
        width: 1
        height: parent.height
        color: UI.Style.divider
    }

    PreviewArea {
        id: area
        anchors.fill: parent
        anchors.leftMargin: 1
        clip: true
        pane: true
        url: pane.shown
        picture: pane.picture
        itemInfo: info
        visible: pane.shown.toString().length > 0
    }

    UI.Label {
        anchors.centerIn: parent
        width: parent.width - 32
        visible: !area.visible
        text: pane.chosen > 1 ? qsTr("Select a single file to preview.") : qsTr("Select a file to preview.")
        color: UI.Style.inkMuted
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
    }
}
