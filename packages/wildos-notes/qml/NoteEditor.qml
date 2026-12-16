import QtQuick
import WildOS.Notes
import WildOS.UI as UI

// The text of a note, edited as Markdown with the marks styled as you type
// (MarkdownEditor): what is saved is exactly what was typed. Checklist
// boxes, bullets and pictures are drawn over the marks they stand for.
Item {
    id: root

    property string baseDir
    property string placeholderText
    property bool readOnly: false
    // The view this scrolls in, kept on the cursor while typing.
    property Flickable flickable
    property bool loading: false
    property int layoutTick: 0
    property int lastCursor: 0
    readonly property alias textEdit: edit
    readonly property alias markdown: editor

    // The text changed; the note reads it from the editor after a pause,
    // so a key press costs no more than the key.
    signal edited()

    implicitHeight: Math.max(edit.contentHeight, metrics.height * 1.5)

    function load(text) {
        loading = true;
        editor.setText(text);
        edit.cursorPosition = 0;
        lastCursor = 0;
        loading = false;
        layoutTick++;
    }
    function text() {
        return editor.text();
    }
    function focusStart() {
        edit.forceActiveFocus();
        edit.cursorPosition = editor.clampCursor(0, 0);
    }
    function focusEnd() {
        edit.forceActiveFocus();
        edit.cursorPosition = edit.length;
    }
    function select(range) {
        if (range && range.start !== undefined) {
            edit.select(range.start, range.end);
        }
        edit.forceActiveFocus();
    }
    function wrapWith(open, close) {
        select(editor.wrap(edit.selectionStart, edit.selectionEnd, open, close));
    }
    function heading() {
        edit.cursorPosition = editor.toggleHeading(edit.cursorPosition);
        edit.forceActiveFocus();
    }
    function list(kind) {
        const had = edit.selectionStart !== edit.selectionEnd;
        const range = editor.toggleList(edit.selectionStart, edit.selectionEnd, kind);
        if (had) {
            select(range);
        } else {
            edit.cursorPosition = editor.clampCursor(range.end, range.end);
            edit.forceActiveFocus();
        }
    }
    function link() {
        select(editor.insertLink(edit.selectionStart, edit.selectionEnd));
    }
    function table() {
        edit.cursorPosition = editor.insertTable(edit.cursorPosition);
        edit.forceActiveFocus();
    }
    function picture(url) {
        const to = editor.insertImage(edit.cursorPosition, url);
        if (to >= 0) {
            edit.cursorPosition = to;
        }
        edit.forceActiveFocus();
        return to >= 0;
    }
    function current() {
        return editor.lineKind(edit.cursorPosition);
    }
    function formats() {
        return editor.formatsAt(edit.cursorPosition);
    }
    function undo() {
        editor.undo();
        edit.forceActiveFocus();
    }
    function redo() {
        editor.redo();
        edit.forceActiveFocus();
    }
    function paste(plain) {
        const to = editor.paste(edit.selectionStart, edit.selectionEnd, plain);
        if (to >= 0) {
            edit.cursorPosition = to;
        }
    }

    FontMetrics {
        id: metrics
        font: edit.font
    }

    MarkdownEditor {
        id: editor
        document: edit.textDocument
        cursorPosition: edit.cursorPosition
        baseDir: root.baseDir
        ink: UI.Style.ink
        inkMuted: UI.Style.inkMuted
        inkSubtle: UI.Style.inkSubtle
        link: UI.Style.accentText
        codeFill: UI.Style.surfaceControl
        fontFamily: UI.Style.fontFamily
        scale: UI.Style.textScale
        maxImageWidth: Math.max(120, Math.min(480, Math.round(edit.width)))
        // A highlighter pen's yellow, softer on dark.
        highlightFill: UI.Style.dark ? Qt.rgba(0.98, 0.82, 0.25, 0.32) : Qt.rgba(1, 0.86, 0.1, 0.5)
        findFill: Qt.rgba(UI.Style.warning.r, UI.Style.warning.g, UI.Style.warning.b, UI.Style.dark ? 0.2 : 0.16)
        findCurrentFill: Qt.rgba(UI.Style.warning.r, UI.Style.warning.g, UI.Style.warning.b, UI.Style.dark ? 0.55 : 0.42)
        onMarkersChanged: root.layoutTick++
    }

    TextEdit {
        id: edit
        width: parent.width
        wrapMode: TextEdit.Wrap
        textFormat: TextEdit.PlainText
        readOnly: root.readOnly
        selectByMouse: true
        persistentSelection: true
        font.family: UI.Style.fontFamily
        font.pixelSize: UI.Style.px(14.5)
        color: UI.Style.ink
        selectionColor: UI.Style.textSelection
        selectedTextColor: UI.Style.ink
        Accessible.role: Accessible.EditableText
        Accessible.name: qsTr("Note")
        Accessible.multiLine: true

        onTextChanged: {
            if (!root.loading) {
                root.edited();
            }
        }
        onContentHeightChanged: root.layoutTick++
        onWidthChanged: root.layoutTick++
        onCursorPositionChanged: {
            if (selectionStart === selectionEnd && !root.loading) {
                const to = editor.clampCursor(cursorPosition, root.lastCursor);
                if (to !== cursorPosition) {
                    cursorPosition = to;
                    return;
                }
            }
            root.lastCursor = cursorPosition;
        }
        onCursorRectangleChanged: {
            const view = root.flickable;
            if (!view || !activeFocus) {
                return;
            }
            const at = edit.mapToItem(view.contentItem, cursorRectangle.x, cursorRectangle.y);
            if (at.y < view.contentY + 8) {
                view.contentY = Math.max(0, at.y - 8);
            } else if (at.y + cursorRectangle.height > view.contentY + view.height - 24) {
                view.contentY = Math.min(Math.max(0, view.contentHeight - view.height), at.y + cursorRectangle.height - view.height + 24);
            }
        }

        Keys.onPressed: event => {
            const selected = selectionStart !== selectionEnd;
            const control = (event.modifiers & Qt.ControlModifier) !== 0;
            const shift = (event.modifiers & Qt.ShiftModifier) !== 0;
            if (textMenu.isMenuKey(event)) {
                textMenu.openAtCaret();
                event.accepted = true;
                return;
            }
            if (readOnly) {
                return;
            }
            if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                if (control) {
                    return;
                }
                if (selected) {
                    remove(selectionStart, selectionEnd);
                }
                const to = editor.handleReturn(cursorPosition, shift);
                if (to >= 0) {
                    cursorPosition = to;
                    event.accepted = true;
                } else if (shift) {
                    // Markdown has no line break of its own; Shift+Enter
                    // writes an ordinary one rather than Qt's separator.
                    insert(cursorPosition, "\n");
                    event.accepted = true;
                }
            } else if (event.key === Qt.Key_Backspace && !selected && !control) {
                const to = editor.handleBackspace(cursorPosition);
                if (to >= 0) {
                    cursorPosition = to;
                    event.accepted = true;
                }
            } else if ((event.key === Qt.Key_Tab || event.key === Qt.Key_Backtab) && !control) {
                const to = editor.handleTab(cursorPosition, event.key === Qt.Key_Backtab || shift);
                if (to >= 0) {
                    cursorPosition = to;
                    event.accepted = true;
                }
            } else if ((control && event.key === Qt.Key_V) || (shift && !control && event.key === Qt.Key_Insert)) {
                // Formatted text comes in as Markdown and pictures are
                // saved with the note; Ctrl+Shift+V keeps only the text.
                root.paste(control && shift);
                event.accepted = true;
            } else if (control && event.key === Qt.Key_Z) {
                shift ? editor.redo() : editor.undo();
                event.accepted = true;
            } else if (control && !shift && event.key === Qt.Key_Y) {
                editor.redo();
                event.accepted = true;
            } else if (control && !shift && event.key === Qt.Key_B) {
                root.wrapWith("**", "**");
                event.accepted = true;
            } else if (control && !shift && event.key === Qt.Key_I) {
                root.wrapWith("*", "*");
                event.accepted = true;
            } else if (control && !shift && event.key === Qt.Key_U) {
                root.wrapWith("<u>", "</u>");
                event.accepted = true;
            } else if (control && !shift && event.key === Qt.Key_Minus) {
                // OneNote's strikethrough key.
                root.wrapWith("~~", "~~");
                event.accepted = true;
            } else if (control && (event.modifiers & Qt.AltModifier) && event.key === Qt.Key_H) {
                root.wrapWith("==", "==");
                event.accepted = true;
            } else if (control && !shift && event.key === Qt.Key_K) {
                root.link();
                event.accepted = true;
            } else if (control && shift && event.key === Qt.Key_L) {
                root.list("check");
                event.accepted = true;
            }
        }

        // Undo goes through the editor, as Ctrl+Z does, so stepping back
        // keeps each edit's line spacing with it.
        UI.TextMenu {
            id: textMenu
            undoAction: () => editor.undo()
        }

        // Ctrl+click follows a link, as in other editors; a plain click
        // puts the cursor in it to change it.
        TapHandler {
            acceptedModifiers: Qt.ControlModifier
            onTapped: point => {
                const url = editor.linkAt(edit.positionAt(point.position.x, point.position.y));
                if (url.length > 0) {
                    Qt.openUrlExternally(url);
                }
            }
        }
    }

    UI.Label {
        visible: edit.length === 0 && !root.readOnly
        width: parent.width
        text: root.placeholderText
        size: 14.5
        color: UI.Style.inkPlaceholder
        wrapMode: Text.Wrap
    }

    Repeater {
        model: editor.markers

        // Rows stay put while typing (MarkerModel), so a box or picture is
        // only moved, never made again.
        delegate: Item {
            id: marker

            required property string kind
            required property int pos
            required property bool checked
            required property int block
            required property string source
            required property int imageWidth
            required property int imageHeight
            required property string line

            readonly property rect at: {
                root.layoutTick;
                // Marks from the text before a new note was loaded may point
                // past its end for a moment.
                return pos <= edit.length ? edit.positionToRectangle(pos) : Qt.rect(0, 0, 0, 0);
            }
            // The text line the mark sits on, not the extra line spacing.
            readonly property real lineMiddle: at.y + Math.min(at.height, metrics.height) / 2
            readonly property bool caretHere: edit.activeFocus && editor.cursorBlock === block

            Loader {
                sourceComponent: marker.kind === "check" ? checkBox : marker.kind === "bullet" ? bullet : picture
            }

            Component {
                id: checkBox

                // The system check box, so a ticked item draws its tick in
                // as a ticked box does everywhere else.
                UI.CheckBox {
                    x: marker.at.x - 1
                    y: Math.round(marker.lineMiddle - height / 2)
                    width: 20
                    height: 20
                    checkable: false
                    checked: marker.checked
                    focusPolicy: Qt.NoFocus
                    hoverEnabled: !root.readOnly
                    onClicked: {
                        if (!root.readOnly) {
                            editor.toggleCheck(marker.pos);
                        }
                    }

                    HoverHandler {
                        enabled: !root.readOnly
                        cursorShape: Qt.PointingHandCursor
                    }
                }
            }

            Component {
                id: bullet

                Rectangle {
                    x: marker.at.x + 7
                    y: Math.round(marker.lineMiddle - height / 2)
                    width: 5
                    height: 5
                    radius: 2.5
                    color: UI.Style.ink
                }
            }

            Component {
                id: picture

                Item {
                    x: marker.at.x
                    y: marker.at.y + 4
                    width: marker.imageWidth
                    height: marker.imageHeight

                    Image {
                        anchors.fill: parent
                        source: marker.source
                        sourceSize.width: width * 2
                        sourceSize.height: height * 2
                        fillMode: Image.PreserveAspectFit
                        asynchronous: true
                        smooth: true
                        mipmap: true
                    }

                    // With the caret on the picture's line it is outlined,
                    // as a picture picked in Word is, and its link shows in
                    // a small tag on it rather than in place of it.
                    Rectangle {
                        visible: marker.caretHere
                        anchors.fill: parent
                        anchors.margins: -3
                        radius: UI.Style.radiusSm
                        color: "transparent"
                        border.width: 2
                        border.color: UI.Style.accent
                    }
                    Rectangle {
                        visible: marker.caretHere
                        x: 6
                        y: parent.height - height - 6
                        width: Math.min(parent.width - 12, linkLabel.implicitWidth + 12)
                        height: linkLabel.implicitHeight + 6
                        radius: UI.Style.radiusSm
                        color: UI.Style.glassMenu
                        border.width: 1
                        border.color: UI.Style.borderMenu

                        UI.Label {
                            id: linkLabel
                            anchors.fill: parent
                            anchors.leftMargin: 6
                            anchors.rightMargin: 6
                            verticalAlignment: Text.AlignVCenter
                            text: marker.line
                            size: 11.5
                            color: UI.Style.inkMuted
                            elide: Text.ElideMiddle
                        }
                    }
                }
            }
        }
    }

    DropArea {
        anchors.fill: parent
        enabled: !root.readOnly && root.baseDir.length > 0
        onDropped: drop => {
            if (!drop.hasUrls) {
                return;
            }
            let at = edit.positionAt(drop.x, drop.y);
            for (const url of drop.urls) {
                if (/\.(png|jpe?g|gif|webp|bmp|svg)$/i.test(url.toString())) {
                    const to = editor.insertImage(at, url);
                    if (to >= 0) {
                        at = to;
                        edit.cursorPosition = to;
                    }
                }
            }
            drop.accept(Qt.CopyAction);
        }
    }
}
