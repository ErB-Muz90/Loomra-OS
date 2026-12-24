import QtQuick
import QtQuick.Layouts
import QtQuick.Templates as T
import QtQuick.Window

// A Loomra OS dialog over a window: a title, a sentence or two, optional body
// content and buttons that say what they do. The glass is the design's one
// drawn dialog (WinApp.dc: radius 18, rgba(25,27,31,0.90), a 0.13 edge,
// dimmed backdrop rgba(12,14,18,0.35)) with Fluent's dialog shadow. Buttons sit at
// the bottom right in Windows 11's order, the main action first and Cancel
// last: [Save] [Don't save] [Cancel]. The dialog moves primary buttons to
// the front itself; the others keep the order they are declared in, so
// declare them as they should read. A dialog whose main button is the one
// that closes it ([Details] [OK], [Copy] [Close]) sets primaryLast to keep
// it at the right-hand end, where Windows puts Close.
//
// Every button gets an access key, as Windows dialogs have: the first free
// letter of its text unless it brings its own ("&Save" or accessKey), shown
// underlined while Alt is held and pressed with Alt and the letter.
//
// `severity` ("info", "warning", "error" or "question") picks the icon, as
// a Windows message box does. Ctrl+C copies the title and text of any
// dialog; the text of a warning or an error can also be selected, and each
// one shown is kept in a list Settings can show later (MessageLog).
//
// size "medium" (at least 440 wide, 24 padding, 18px title, 13px text,
// 36px buttons) is for confirmations inside an app; "large" (at least 640
// wide, 30 / 32 padding, 22px title, 14px text, 40px buttons on a footer
// band) is the WinApp install dialog and other system prompts.
T.Dialog {
    id: control

    property string text
    property string size: "medium"
    property string iconName
    default property alias body: extra.data
    property alias buttons: buttonRow.data
    property bool primaryLast: false
    property string severity
    // Off for a warning that is not news (a preview, a confirmation that
    // only looks like one), so it stays out of the list in Settings.
    property bool keepInHistory: true

    readonly property bool large: size === "large"
    readonly property bool alarming: severity === "warning" || severity === "error"
    readonly property string shownIcon: iconName.length > 0 ? iconName
        : severity === "error" ? "alert" : severity === "warning" ? "warning"
        : severity === "info" ? "info" : severity === "question" ? "question" : ""

    // Title and text, as Ctrl+C on a Windows message box gives them.
    function copyAll() {
        if (bodyText.selectedText.length > 0) {
            bodyText.copy();
            return;
        }
        MessageLog.copy([control.title, control.text].filter(t => t.length > 0).join("\n\n"));
    }

    // Letters already taken inside the dialog by controls that bring their
    // own ("&Remember me"), so the buttons' letters never clash with them.
    function ownKeys(item, into) {
        for (const child of item.children) {
            if (child.accessKeys === true && typeof child.text === "string" && child.visible) {
                const at = AccessKeys.index(child.text);
                if (at >= 0) {
                    into.push(AccessKeys.plain(child.text).charAt(at).toLowerCase());
                } else if (child.accessKey && !buttonRow.picked.includes(child)) {
                    into.push(child.accessKey.toLowerCase());
                }
            }
            ownKeys(child, into);
        }
        return into;
    }

    function giveAccessKeys() {
        for (const b of buttonRow.picked) {
            b.accessKey = "";
        }
        const taken = ownKeys(control.contentItem, []);
        const picked = [];
        for (const b of buttonRow.children) {
            if (b.accessKeys !== true || b.accessKey === undefined || !b.visible || b.accessKey || AccessKeys.index(b.text) >= 0) {
                continue;
            }
            const shown = AccessKeys.plain(b.text);
            const at = AccessKeys.pick(shown, taken.join(""));
            if (at >= 0) {
                b.accessKey = shown.charAt(at).toLowerCase();
                taken.push(b.accessKey);
                picked.push(b);
            }
        }
        buttonRow.picked = picked;
    }

    function holdsFocus(item) {
        for (let i = item; i; i = i.parent) {
            if (i === control.contentItem) {
                return true;
            }
        }
        return false;
    }

    // Enter presses the button that has the keyboard, otherwise the main
    // action, as Windows dialogs do. Fields that use Enter themselves accept
    // it first and never get here.
    function pressDefault(event) {
        const w = control.contentItem.Window.window;
        const f = w ? w.activeFocusItem : null;
        const shown = Array.from(buttonRow.children).filter(b => b.visible && b.enabled && b.clicked !== undefined);
        let target = shown.find(b => b === f);
        if (!target) {
            const primaries = shown.filter(b => b.primary === true);
            target = primaries[primaries.length - 1];
        }
        if (target) {
            target.clicked();
        } else {
            event.accepted = false;
        }
    }

    // Without this the keyboard can stay on whatever opened the dialog
    // behind it, and Enter never reaches the dialog.
    onOpened: {
        const w = contentItem.Window.window;
        if (!holdsFocus(w ? w.activeFocusItem : null)) {
            contentItem.forceActiveFocus(Qt.PopupFocusReason);
        }
        if (alarming && keepInHistory) {
            MessageLog.record(severity, title, text);
        }
    }
    // Once its buttons count as shown, which they don't before it opens.
    onVisibleChanged: if (visible) Qt.callLater(giveAccessKeys)

    parent: T.Overlay.overlay
    anchors.centerIn: parent
    // 440 or 640 wide unless something in it can't be narrower (a row of
    // links or buttons that doesn't wrap, in a language with longer words
    // than English), then as wide as that needs, up to a limit and 24px
    // clear of the window's edges. Content laid out wider than the card
    // spills over its edge (#242).
    readonly property real contentNeed: Math.max(column.Layout.minimumWidth, buttonRow.implicitWidth)
    width: Math.min(Math.max(large ? 640 : 440, Math.ceil(contentNeed) + leftPadding + rightPadding),
        large ? 800 : 600, parent ? parent.width - 48 : 800)
    implicitHeight: implicitContentHeight + topPadding + bottomPadding
    modal: true
    focus: true
    padding: large ? 32 : 24
    topPadding: large ? 30 : 24
    bottomPadding: 0
    closePolicy: T.Popup.CloseOnEscape

    T.Overlay.modal: Rectangle {
        // Follows the window's rounded corners so no square of shade sits
        // outside them.
        radius: Window.window && Window.window.visibility !== Window.Maximized && Window.window.visibility !== Window.FullScreen ? Style.windowRadius : 0
        color: Style.scrim
        Behavior on opacity {
            id: dimFade
            NumberAnimation {
                duration: Style.motionFast
                easing.type: dimFade.targetValue > 0 ? Easing.BezierSpline : Style.easeExit
                easing.bezierCurve: Style.easeOutCurve
            }
        }
    }

    background: BoxShadow {
        radius: Style.radiusDialog
        surfaceColor: Style.glassDialog
        borderWidth: 1
        borderColor: Style.borderDialog
        color: Style.shadowDialog
        verticalOffset: Style.shadowDialogOffset
        blur: 1.0
        blurMax: Style.shadowDialogBlur
        ambientColor: Style.shadowAmbient
    }

    contentItem: ColumnLayout {
        id: column
        spacing: control.large ? 18 : 12
        focus: true
        Keys.onReturnPressed: event => control.pressDefault(event)
        Keys.onEnterPressed: event => control.pressDefault(event)
        Keys.onPressed: event => {
            if (event.matches(StandardKey.Copy) || (event.key === Qt.Key_Insert && event.modifiers === Qt.ControlModifier)) {
                control.copyAll();
                event.accepted = true;
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 14

            Icon {
                visible: control.shownIcon.length > 0
                name: control.shownIcon
                size: control.large ? 28 : 22
                color: control.severity === "error" ? Style.danger : control.severity === "warning" ? Style.warning : Style.accent
            }

            Label {
                Layout.fillWidth: true
                text: control.title
                size: control.large ? 22 : 18
                font.weight: Style.weightSemiBold
                wrapMode: Text.Wrap
                elide: Text.ElideNone
            }
        }

        Label {
            Layout.fillWidth: true
            visible: control.text.length > 0 && !control.alarming
            text: control.text
            size: control.large ? 14 : 13
            color: Style.inkStatus
            lineHeight: control.large ? 1.55 : 1.4
            wrapMode: Text.Wrap
            elide: Text.ElideNone
        }

        // A warning's or an error's text can be selected with the pointer,
        // to paste into a search or a report. Rich text only for the line
        // spacing, which a TextEdit has no property for.
        TextEdit {
            id: bodyText
            Layout.fillWidth: true
            visible: control.text.length > 0 && control.alarming
            text: visible ? "<div style=\"line-height: " + (control.large ? 155 : 140) + "%\">"
                + control.text.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;").replace(/\n/g, "<br>") + "</div>" : ""
            textFormat: TextEdit.RichText
            readOnly: true
            selectByMouse: true
            activeFocusOnPress: false
            wrapMode: TextEdit.Wrap
            color: Style.inkStatus
            selectionColor: Style.textSelection
            selectedTextColor: Style.ink
            font.family: Style.fontFamily
            font.pixelSize: Style.px(control.large ? 14 : 13)
            font.letterSpacing: Style.tracking(Style.px(control.large ? 14 : 13))
            Accessible.role: Accessible.StaticText
            Accessible.name: control.text
        }

        ColumnLayout {
            id: extra
            Layout.fillWidth: true
            visible: children.length > 0
            spacing: 8
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.topMargin: control.large ? 10 : 12
            Layout.leftMargin: -control.leftPadding
            Layout.rightMargin: -control.rightPadding
            Layout.preferredHeight: control.large ? 76 : 68
            bottomLeftRadius: Style.radiusDialog
            bottomRightRadius: Style.radiusDialog
            color: control.large ? (Style.dark ? Qt.rgba(7 / 255, 9 / 255, 13 / 255, 0.30) : Style.tone(0.04)) : "transparent"

            Rectangle {
                visible: control.large
                anchors.left: parent.left
                anchors.right: parent.right
                height: 1
                color: Style.borderSubtle
            }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: control.leftPadding
                anchors.rightMargin: control.rightPadding
                anchors.topMargin: control.large ? 0 : 4
                anchors.bottomMargin: control.large ? 0 : 20
                spacing: 8

                Item {
                    Layout.fillWidth: true
                }

                // A nested layout fills by default, which would leave a lone
                // button at the left.
                RowLayout {
                    id: buttonRow
                    Layout.fillWidth: false
                    spacing: 8

                    property bool ordering: false
                    // The buttons whose letters giveAccessKeys chose.
                    property var picked: []
                    function arrange() {
                        if (ordering) {
                            return;
                        }
                        ordering = true;
                        const kids = Array.from(children);
                        const primaries = kids.filter(c => c.primary === true);
                        const others = kids.filter(c => c.primary !== true);
                        // Primaries at the front (Windows) or the end. Only
                        // moves anything when they are not there already.
                        // Moving changes children and runs this again, so a
                        // dialog with two primaries (Files' questions) used
                        // to move them for ever, and every move took the
                        // keyboard off the button being clicked and
                        // cancelled the click.
                        const wanted = control.primaryLast ? others.concat(primaries) : primaries.concat(others);
                        if (wanted.some((b, i) => kids[i] !== b)) {
                            // Re-adding an item appends it, so the ones that
                            // should come second are moved to the end, each
                            // group keeping its own order.
                            for (const b of control.primaryLast ? primaries : others) {
                                b.parent = null;
                                b.parent = buttonRow;
                            }
                        }
                        ordering = false;
                    }
                    onChildrenChanged: Qt.callLater(arrange)
                    Component.onCompleted: arrange()
                }
            }
        }
    }

    // As WinUI's ContentDialog: it fades in while settling from a touch
    // larger, 250ms on the decelerate curve.
    enter: Transition {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Style.motionNormal; easing: Style.easeDecelerate }
        NumberAnimation { property: "scale"; from: Style.scaleEnter; to: 1; duration: Style.motionNormal; easing: Style.easeDecelerate }
    }
    exit: Transition {
        NumberAnimation { property: "opacity"; from: 1; to: 0; duration: Style.motionFast; easing: Style.easeAccelerate }
    }
}
