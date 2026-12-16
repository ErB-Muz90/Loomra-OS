pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import WildOS.Files
import WildOS.UI as UI

// Title, rating, tags, comments and authors, editable as in Windows' details
// pane and the Details tab of Properties, for one item or several at once.
// In the pane each change is kept as soon as it is made; in Properties
// (deferred) they wait for OK.
ColumnLayout {
    id: editor

    required property UserMeta meta
    // Label above the value, as the pane sets its rows out.
    property bool stacked: false
    property bool deferred: false
    // What the file itself says, shown greyed out until a value of the
    // person's own is given.
    property string fileTitle: ""
    property string fileAuthors: ""

    property var pendingText: ({})
    property int pendingRating: -2
    property var pendingAdd: []
    property var pendingRemove: []
    readonly property var shownTags: meta.tags.filter(t => !pendingRemove.includes(t)).concat(pendingAdd)
    readonly property bool editable: meta.canEdit

    spacing: 14
    visible: meta.urls.length > 0 && meta.urls.every(u => u.toString().startsWith("file:"))

    function placeholderFor(field, fallback) {
        if (meta.mixed.includes(field)) {
            return qsTr("(Multiple values)");
        }
        if (field === "title" && fileTitle.length > 0) {
            return fileTitle;
        }
        if (field === "authors" && fileAuthors.length > 0) {
            return fileAuthors;
        }
        return editable ? fallback : "";
    }

    function setText(field, text) {
        if (deferred) {
            const next = Object.assign({}, pendingText);
            next[field] = text;
            pendingText = next;
        } else if (text !== meta[field] && !(text.length === 0 && meta.mixed.includes(field))) {
            meta.setText(field, text);
        }
    }

    function setRating(count) {
        if (deferred) {
            pendingRating = count;
        } else {
            meta.setRating(count);
        }
    }

    function addTag(tag) {
        if (!deferred) {
            meta.addTag(tag);
        } else if (pendingRemove.includes(tag)) {
            pendingRemove = pendingRemove.filter(t => t !== tag);
        } else if (!meta.tags.includes(tag)) {
            pendingAdd = pendingAdd.concat([tag]);
        }
    }

    function removeTag(tag) {
        if (!deferred) {
            meta.removeTag(tag);
        } else if (pendingAdd.includes(tag)) {
            pendingAdd = pendingAdd.filter(t => t !== tag);
        } else {
            pendingRemove = pendingRemove.concat([tag]);
        }
    }

    // Keeps what is waiting, for OK in Properties.
    function commit() {
        if (!editable) {
            return;
        }
        for (const field in pendingText) {
            const text = pendingText[field];
            if (text !== meta[field] && !(text.length === 0 && meta.mixed.includes(field))) {
                meta.setText(field, text);
            }
        }
        if (pendingRating >= 0 && pendingRating !== meta.rating) {
            meta.setRating(pendingRating);
        }
        for (const tag of pendingRemove) {
            meta.removeTag(tag);
        }
        for (const tag of pendingAdd) {
            meta.addTag(tag);
        }
        discard();
    }

    function discard() {
        pendingText = {};
        pendingRating = -2;
        pendingAdd = [];
        pendingRemove = [];
    }

    Connections {
        target: editor.meta
        function onUrlsChanged() {
            editor.discard();
        }
    }

    component MetaRow: GridLayout {
        id: row
        property string label
        default property alias content: holder.data
        Layout.fillWidth: true
        columns: editor.stacked ? 1 : 2
        columnSpacing: 12
        rowSpacing: 3

        UI.Label {
            Layout.preferredWidth: editor.stacked ? -1 : 120
            Layout.alignment: Qt.AlignTop
            Layout.topMargin: editor.stacked || !editor.editable ? 0 : 8
            text: row.label
            size: editor.stacked ? 12 : 14
            color: UI.Style.inkMuted
        }

        Item {
            id: holder
            Layout.fillWidth: true
            implicitHeight: children.length > 0 ? children[0].implicitHeight : 0
        }
    }

    component TextValue: Item {
        id: value
        property string field
        property string fallback
        readonly property string current: editor.pendingText[field] ?? editor.meta[field]
        width: parent ? parent.width : 0
        implicitHeight: editor.editable ? box.implicitHeight : shown.implicitHeight

        UI.TextField {
            id: box
            visible: editor.editable
            width: parent.width
            placeholderText: editor.placeholderFor(value.field, value.fallback)
            accessibleName: value.fallback
            maximumLength: value.field === "comment" ? 2000 : 300
            onTextEdited: if (editor.deferred) editor.setText(value.field, text)
            onEditingFinished: if (!editor.deferred && !textMenuOpen) editor.setText(value.field, text)
            Component.onCompleted: text = value.current
            Connections {
                target: editor.meta
                function onChanged() {
                    if (!box.activeFocus) {
                        box.text = value.current;
                    }
                }
            }
        }

        UI.Label {
            id: shown
            visible: !editor.editable
            width: parent.width
            text: value.current.length > 0 ? value.current : editor.placeholderFor(value.field, "")
            color: value.current.length > 0 ? UI.Style.ink : UI.Style.inkMuted
            wrapMode: Text.Wrap
            elide: Text.ElideNone
        }
    }

    MetaRow {
        label: qsTr("Title")
        TextValue { field: "title"; fallback: qsTr("Add a title") }
    }

    MetaRow {
        label: qsTr("Rating")
        Item {
            implicitHeight: 24
            Stars {
                y: 4
                editable: editor.editable
                value: editor.pendingRating >= 0 ? editor.pendingRating : editor.meta.rating
                onPicked: count => editor.setRating(count)
            }
        }
    }

    MetaRow {
        label: qsTr("Tags")
        TagsField {
            width: parent ? parent.width : 0
            editable: editor.editable
            tags: editor.shownTags
            placeholder: editor.editable ? qsTr("Add a tag") : ""
            suggest: () => editor.meta.knownTags()
            onAdded: tag => editor.addTag(tag)
            onRemoved: tag => editor.removeTag(tag)
        }
    }

    MetaRow {
        label: qsTr("Comments")
        TextValue { field: "comment"; fallback: qsTr("Add comments") }
    }

    MetaRow {
        label: qsTr("Authors")
        TextValue { field: "authors"; fallback: qsTr("Add an author") }
    }

    UI.Label {
        visible: editor.meta.reason.length > 0
        Layout.fillWidth: true
        text: editor.meta.reason
        size: 12
        color: UI.Style.inkMuted
        wrapMode: Text.Wrap
        elide: Text.ElideNone
    }
}
