pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Window
import WildOS.Files
import WildOS.UI as UI

// Quick Look (Space on a selected item), as on a Mac or PowerToys Peek: a
// window of its own over Files with a preview of the item. Space or Escape
// closes it, the arrow keys move the selection in Files and the preview
// follows, Enter opens the item.
UI.AppWindow {
    id: ql

    required property var view
    property url url
    // Where the item sits in the folder, and whether the folder's listing
    // already says it is a picture. Pictures are known from the listing, so
    // stepping from one to the next never waits for the file to be looked
    // at again, and its neighbours can be made ready.
    property int row: -1
    property bool picture: false
    readonly property string kind: stage.kind
    readonly property string appName: info.opensWith

    deep: true
    stateKey: "preview"
    width: 920
    height: 660
    minimumWidth: 480
    minimumHeight: 360
    title: info.name

    function isPicture(at) {
        const f = view.folder;
        return at >= 0 && at < f.count && f.urlAt(at).toString().startsWith("file:") && stage.showsAsPicture(f.mimeAt(at));
    }

    function look(itemUrl, at) {
        const forwards = at >= row;
        const known = isPicture(at);
        const near = [];
        if (known) {
            for (const r of forwards ? [at + 1, at - 1] : [at - 1, at + 1]) {
                if (isPicture(r)) {
                    near.push(view.folder.urlAt(r).toString());
                }
            }
        }
        row = at;
        stage.ahead = near;
        // Ordered so the preview never passes through a state where the
        // old item is taken for a picture, or the new one for a file.
        if (known) {
            url = itemUrl;
            picture = true;
        } else {
            picture = false;
            url = itemUrl;
        }
    }

    function show(itemUrl) {
        look(itemUrl, view.folder.rowForUrl(itemUrl));
        visible = true;
        raise();
        requestActivate();
        body.forceActiveFocus();
    }

    // Opens the item shown, as Enter on it in Files would, even when more
    // than one item is selected there.
    function openItem() {
        const f = view.folder;
        const row = f.rowForUrl(url);
        close();
        f.activate(row);
    }

    function openWithApp() {
        if (info.isDir || appName.length > 0) {
            openItem();
            return;
        }
        const target = url;
        close();
        view.chooseApp([target]);
    }

    // Hiding unloads the preview, which stops a video or song playing on.
    onVisibleChanged: {
        if (!visible) {
            picture = false;
            row = -1;
            url = "";
            if (view.Window.window) {
                view.Window.window.requestActivate();
            }
            view.focusContent();
        }
    }

    ItemInfo {
        id: info
        urls: ql.url.toString().length > 0 ? [ql.url] : []
    }

    // The preview follows the item the arrow keys or a click land on in
    // Files, and goes away when Files moves to another folder or tab.
    Connections {
        target: ql.visible ? ql.view.folder : null
        function onCurrentIndexChanged() {
            const f = ql.view.folder;
            if (f.currentIndex >= 0 && f.isSelected(f.currentIndex)) {
                ql.look(f.urlAt(f.currentIndex), f.currentIndex);
            }
        }
        function onUrlChanged() {
            ql.close();
        }
    }

    Connections {
        target: ql.view
        function onFolderChanged() {
            if (ql.visible) {
                ql.close();
            }
        }
    }

    Shortcut {
        sequences: ["Space", "Escape"]
        onActivated: ql.close()
    }
    Shortcut {
        sequences: ["Left"]
        onActivated: ql.view.quickLookStep(-1, false)
    }
    Shortcut {
        sequences: ["Right"]
        onActivated: ql.view.quickLookStep(1, false)
    }
    Shortcut {
        sequences: ["Up"]
        onActivated: ql.view.quickLookStep(-1, true)
    }
    Shortcut {
        sequences: ["Down"]
        onActivated: ql.view.quickLookStep(1, true)
    }
    Shortcut {
        sequences: ["Return", "Enter"]
        onActivated: ql.openItem()
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: ql.maximised ? 0 : 1
        spacing: 0

        UI.TitleBar {
            Layout.fillWidth: true
            frame: ql.frame
            buttons.showMinimise: false

            Row {
                x: -2
                width: parent.width
                height: parent.height
                spacing: 10

                UI.ThemeIcon {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 16
                    height: 16
                    name: info.iconName
                }

                UI.Label {
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 26
                    text: info.name
                    font.weight: UI.Style.weightMedium
                    color: ql.active ? UI.Style.ink : UI.Style.inkMuted
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 1
            color: UI.Style.divider
        }

        FocusScope {
            id: body
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true

            PreviewArea {
                id: stage
                anchors.fill: parent
                url: ql.url
                picture: ql.picture
                itemInfo: info
            }
        }

        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 1
            color: UI.Style.divider
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.preferredHeight: 56
            Layout.leftMargin: 18
            Layout.rightMargin: 14
            spacing: 12

            UI.Label {
                Layout.fillWidth: true
                text: [info.type, info.isDir ? info.contains : info.size, info.modified].filter(s => s.length > 0).join("   ·   ")
                color: UI.Style.inkMuted
                font.pixelSize: UI.Style.px(12)
            }

            UI.Button {
                focusPolicy: Qt.TabFocus
                kind: "primary"
                text: info.isDir ? qsTr("Open") : ql.appName.length > 0 ? qsTr("Open with %1").arg(ql.appName) : qsTr("Open with…")
                visible: ql.url.toString().length > 0
                onClicked: ql.openWithApp()
            }
        }
    }
}
