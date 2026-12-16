import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import WildOS.Mail
import WildOS.UI as UI

// The reading pane (MailMicrosoft.dc): subject, sender, the pictures
// notice, attachments, the message and the reply buttons under it.
Rectangle {
    id: pane

    // Moving to another message keeps the one on screen until the next is
    // ready, then swaps them in one frame and fades only the body in, as
    // Outlook does. Stepping through the list swaps with no fade at all.
    property real bodyOpacity: 1
    NumberAnimation {
        id: bodyFade
        target: pane
        property: "bodyOpacity"
        from: 0
        to: 1
        duration: UI.Style.motionFast
        easing: UI.Style.easeOut
    }
    // Designed mail is turned dark in dark mode, as in Outlook; "Switch
    // background" puts a sender back on their light design.
    readonly property bool darkSheet: UI.Style.dark && message.paper && !message.lightSheet
    property string lastShown: ""
    property bool lastReady: false
    Connections {
        target: message
        function onLoaded() {
            const fresh = message.shownKey !== pane.lastShown;
            if (fresh) {
                keyScroll.stop();
                flick.contentY = 0;
            }
            if (message.ready && (fresh || !pane.lastReady)) {
                if (message.quick) {
                    bodyFade.stop();
                    pane.bodyOpacity = 1;
                } else {
                    bodyFade.restart();
                }
            }
            pane.lastShown = message.shownKey;
            pane.lastReady = message.ready;
        }
        function onUnsubscribeFinished(done, openUrl) {
            if (!done && openUrl.length > 0) {
                Qt.openUrlExternally(openUrl);
            }
        }
    }

    // The keys Windows readers page and scroll with, eased the way the
    // mouse wheel is (220 ms, Style.easeOut).
    NumberAnimation {
        id: keyScroll
        target: flick
        property: "contentY"
        duration: UI.Style.reducedMotion ? 0 : 220
        easing: UI.Style.easeOut
    }
    function scrollBy(delta) {
        const end = Math.max(0, flick.contentHeight - flick.height);
        const from = keyScroll.running ? keyScroll.to : flick.contentY;
        const to = Math.max(0, Math.min(end, from + delta));
        keyScroll.stop();
        keyScroll.from = flick.contentY;
        keyScroll.to = to;
        keyScroll.start();
    }
    // A screen at a time, keeping a line of the last one in view.
    function scrollPage(forward) {
        scrollBy((forward ? 1 : -1) * Math.max(40, flick.height * 0.9));
    }
    Keys.onPressed: function (event) {
        if (!pane.showing || (event.modifiers & (Qt.AltModifier | Qt.MetaModifier))) {
            return;
        }
        const ctrl = event.modifiers & Qt.ControlModifier;
        switch (event.key) {
        case Qt.Key_Space:
            if (ctrl) {
                return;
            }
            pane.scrollPage(!(event.modifiers & Qt.ShiftModifier));
            break;
        case Qt.Key_PageDown:
            pane.scrollPage(true);
            break;
        case Qt.Key_PageUp:
            pane.scrollPage(false);
            break;
        case Qt.Key_Down:
            pane.scrollBy(40);
            break;
        case Qt.Key_Up:
            pane.scrollBy(-40);
            break;
        case Qt.Key_Home:
            pane.scrollBy(-flick.contentHeight);
            break;
        case Qt.Key_End:
            pane.scrollBy(flick.contentHeight);
            break;
        default:
            return;
        }
        event.accepted = true;
    }

    property alias view: message
    // The message shown: the list's selection, or one fixed message in its
    // own window.
    property string messageKey: MailEngine.selected

    signal reply(string mode)
    // A draft opened from Drafts: carry on writing it.
    signal editDraft()
    signal moreMenu(real x, real y, Item from)
    signal openLink(string url)
    // An invitation's Forward: the .ics to attach to a new message.
    signal forwardInvitation(url file, string title)
    signal saved(string path)
    // The back arrow of a narrow window, where the message takes the list's
    // place.
    property bool showBack: false
    signal back()

    radius: UI.Style.radiusPanel
    // Light panes sit lighter than the window behind, as Windows 11's do,
    // matching the message list.
    color: UI.Style.dark || UI.Style.contrast ? UI.Style.surfaceRest : UI.Style.surfaceRaised
    border.width: 1
    border.color: UI.Style.borderSubtle
    clip: true

    MessageView {
        id: message
        key: pane.messageKey
        onAttachmentSaved: function (path) {
            pane.saved(path);
        }
    }

    // The whole message is in: what printing and the menus need.
    readonly property bool hasMessage: message.ready && message.error.length === 0
    // Something to show, if only the header from the list while the body
    // is on its way.
    readonly property bool showing: message.shownKey.length > 0 && message.error.length === 0

    signal printFailed()

    function print() {
        if (hasMessage && !html.print()) {
            pane.printFailed();
        }
    }

    // Nothing selected (MailMsStates.dc).
    ColumnLayout {
        anchors.centerIn: parent
        visible: message.key.length === 0
        spacing: 6

        MailIcon {
            Layout.alignment: Qt.AlignHCenter
            name: "mail"
            size: 40
            strokeWidth: 1.4
            color: UI.Style.inkSubtle
        }
        UI.Label {
            Layout.alignment: Qt.AlignHCenter
            text: qsTr("Select a message to read")
            size: 15
            font.weight: UI.Style.weightSemiBold
        }
        UI.Label {
            Layout.alignment: Qt.AlignHCenter
            text: qsTr("Nothing is selected")
            size: 13
            color: UI.Style.inkMuted
        }
    }

    ColumnLayout {
        anchors.centerIn: parent
        width: parent.width - 80
        visible: message.key.length > 0 && !message.loading && message.error.length > 0
        spacing: 8

        UI.Label {
            Layout.alignment: Qt.AlignHCenter
            text: qsTr("This message couldn't be opened")
            size: 15
            font.weight: UI.Style.weightSemiBold
        }
        UI.Label {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            text: MailEngine.online ? message.error : qsTr("It hasn't been downloaded yet. It will open once you're back online.")
            size: 13
            color: UI.Style.inkMuted
        }
        UI.LinkButton {
            Layout.alignment: Qt.AlignHCenter
            text: qsTr("Try again")
            size: 13
            onClicked: message.reload()
        }
    }

    Flickable {
        id: flick
        anchors.fill: parent
        visible: pane.showing
        contentWidth: width
        contentHeight: header.height + html.contentHeight + footer.height + 24
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        QQC.ScrollBar.vertical: UI.ScrollBar {}

        ColumnLayout {
            id: header
            width: flick.width
            spacing: 0

            RowLayout {
                Layout.fillWidth: true
                Layout.topMargin: 16
                Layout.leftMargin: pane.showBack ? 56 : 22
                Layout.rightMargin: 22
                Layout.bottomMargin: 10
                spacing: 10

                UI.Label {
                    Layout.fillWidth: true
                    text: message.subject.length > 0 ? message.subject : qsTr("(No subject)")
                    size: 19
                    font.weight: UI.Style.weightSemiBold
                    wrapMode: Text.WordWrap
                }
                Rectangle {
                    visible: message.accountName.length > 0
                    Layout.alignment: Qt.AlignTop
                    Layout.topMargin: 4
                    implicitWidth: tag.implicitWidth + 16
                    implicitHeight: tag.implicitHeight + 4
                    radius: 4
                    color: UI.Style.accentChip

                    UI.Label {
                        id: tag
                        anchors.centerIn: parent
                        text: message.accountName
                        size: 11.5
                        color: UI.Style.accentText
                    }
                }
            }

            // The message's categories, read again whenever a row changes,
            // as categorising happens from the list and the menus.
            CategoryTags {
                id: openTags
                property int revision: 0
                Layout.fillWidth: true
                Layout.leftMargin: 22
                Layout.rightMargin: 22
                Layout.bottomMargin: 10
                model: openTags.revision >= 0 && message.shownKey.length > 0 ? MailEngine.messages.categoriesOf(message.shownKey) : []
                Connections {
                    target: MailEngine.messages
                    function onDataChanged() {
                        openTags.revision++;
                    }
                    function onCategoriesChanged() {
                        openTags.revision++;
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.leftMargin: 14
                Layout.rightMargin: 14
                implicitHeight: senderRow.implicitHeight + 24
                radius: UI.Style.radiusSm
                color: UI.Style.surfaceRaised

                RowLayout {
                    id: senderRow
                    anchors.fill: parent
                    anchors.margins: 12
                    spacing: 12

                    SenderBadge {
                        id: senderBadge
                        size: 40
                        // Opening a message never asks for a logo; the list
                        // already did when the sender showed there.
                        image: SenderImages.revision >= 0 ? SenderImages.imageFor(message.fromAddress, false) : ""
                        Component.onCompleted: refresh()
                        function refresh() {
                            initials = MailEngine.initialsOf(message.fromName.length > 0 ? message.fromName : message.fromAddress);
                            colourIndex = MailEngine.colourOf(message.fromAddress);
                        }
                        Connections {
                            target: message
                            function onLoaded() {
                                senderBadge.refresh();
                            }
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2

                        UI.Label {
                            Layout.fillWidth: true
                            text: message.fromName
                            size: 14
                            font.weight: UI.Style.weightSemiBold
                            elide: Text.ElideRight

                            UI.Tooltip {
                                visible: fromHover.hovered
                                text: message.fromAddress
                            }
                            HoverHandler {
                                id: fromHover
                            }
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8

                            UI.Label {
                                Layout.fillWidth: true
                                visible: message.ready
                                text: qsTr("To: %1").arg(message.to) + (message.cc.length > 0 ? qsTr("   Cc: %1").arg(message.cc) : "")
                                size: 12
                                color: UI.Style.inkMuted
                                elide: Text.ElideRight
                            }
                            // From the list's own header (List-Unsubscribe),
                            // as Outlook and Gmail offer it.
                            UI.LinkButton {
                                visible: message.ready && message.canUnsubscribe
                                enabled: !message.unsubscribed
                                text: message.unsubscribed ? qsTr("Unsubscribed") : qsTr("Unsubscribe")
                                size: 12
                                onClicked: unsubscribeConfirm.open()
                            }
                        }
                    }

                    ColumnLayout {
                        spacing: 2

                        Row {
                            Layout.alignment: Qt.AlignRight
                            CommandButton {
                                visible: message.ready && message.paper && UI.Style.dark
                                iconOnly: true
                                iconName: pane.darkSheet ? "sun" : "moon"
                                tip: qsTr("Switch background")
                                onClicked: message.lightSheet = !message.lightSheet
                            }
                            CommandButton {
                                enabled: pane.hasMessage
                                iconOnly: true
                                iconName: "reply"
                                tip: qsTr("Reply")
                                onClicked: pane.reply("reply")
                            }
                            CommandButton {
                                enabled: pane.hasMessage
                                iconOnly: true
                                iconName: "reply-all"
                                tip: qsTr("Reply all")
                                onClicked: pane.reply("replyAll")
                            }
                            CommandButton {
                                enabled: pane.hasMessage
                                iconOnly: true
                                iconName: "forward"
                                tip: qsTr("Forward")
                                onClicked: pane.reply("forward")
                            }
                            CommandButton {
                                id: moreButton
                                iconOnly: true
                                iconName: "more"
                                tip: qsTr("More actions")
                                onClicked: pane.moreMenu(0, height + 4, moreButton)
                            }
                        }
                        UI.Label {
                            Layout.alignment: Qt.AlignRight
                            text: message.date
                            size: 12
                            color: UI.Style.inkMuted
                        }
                    }
                }
            }

            InvitationCard {
                onForwardRequested: function (file, title) {
                    pane.forwardInvitation(file, title);
                }
                Layout.fillWidth: true
                Layout.leftMargin: 14
                Layout.rightMargin: 14
                Layout.topMargin: visible ? 10 : 0
                ics: pane.hasMessage ? message.calendarData : ""
                messageKey: message.shownKey
                accountId: message.shownKey.split("\u001f")[0]
                myEmail: {
                    const a = MailEngine.account(accountId);
                    return a && a.email ? a.email : "";
                }
            }

            // A draft reads as Outlook shows one, with the way back into it.
            Rectangle {
                visible: pane.hasMessage && MailEngine.isDraft(message.shownKey)
                Layout.fillWidth: true
                Layout.leftMargin: 14
                Layout.rightMargin: 14
                Layout.topMargin: 10
                implicitHeight: draftNotice.implicitHeight + 16
                radius: UI.Style.radiusXs
                color: UI.Style.accentSoft
                border.width: 1
                border.color: Qt.alpha(UI.Style.accent, 0.3)

                RowLayout {
                    id: draftNotice
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    anchors.rightMargin: 12
                    spacing: 10

                    MailIcon {
                        name: "edit"
                        size: 15
                        color: UI.Style.accentText
                    }
                    UI.Label {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        size: 12.5
                        text: qsTr("This message hasn't been sent.")
                    }
                    UI.LinkButton {
                        text: qsTr("Edit draft")
                        size: 13
                        onClicked: pane.editDraft()
                    }
                }
            }

            // A read receipt the sender asked for, answered as Outlook asks:
            // send one or don't. Never sent without the person saying so.
            Rectangle {
                visible: message.receiptRequested
                Layout.fillWidth: true
                Layout.leftMargin: 14
                Layout.rightMargin: 14
                Layout.topMargin: 10
                implicitHeight: receiptNotice.implicitHeight + 16
                radius: UI.Style.radiusXs
                color: UI.Style.accentSoft
                border.width: 1
                border.color: Qt.alpha(UI.Style.accent, 0.3)

                RowLayout {
                    id: receiptNotice
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    anchors.rightMargin: 12
                    spacing: 10

                    MailIcon {
                        name: "read-unread"
                        size: 15
                        color: UI.Style.accentText
                    }
                    UI.Label {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        size: 12.5
                        text: qsTr("%1 asked for a read receipt. Do you want to send one?").arg(message.fromName || message.fromAddress)
                    }
                    UI.LinkButton {
                        text: qsTr("Send receipt")
                        size: 13
                        onClicked: message.answerReceipt(true)
                    }
                    UI.LinkButton {
                        text: qsTr("Don't send")
                        size: 13
                        onClicked: message.answerReceipt(false)
                    }
                }
            }

            // Pictures from the web wait for the person (MailMicrosoft.dc).
            Rectangle {
                visible: message.remoteImages > 0
                Layout.fillWidth: true
                Layout.leftMargin: 14
                Layout.rightMargin: 14
                Layout.topMargin: 10
                implicitHeight: notice.implicitHeight + 16
                radius: UI.Style.radiusXs
                color: message.showPictures ? UI.Style.successSoft : UI.Style.warningSoft
                border.width: 1
                border.color: message.showPictures ? Qt.alpha(UI.Style.success, 0.3) : Qt.alpha(UI.Style.warning, 0.3)

                RowLayout {
                    id: notice
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    anchors.rightMargin: 12
                    spacing: 10

                    MailIcon {
                        name: "shield"
                        size: 15
                        color: message.showPictures ? UI.Style.success : UI.Style.warning
                    }
                    UI.Label {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        size: 12.5
                        text: !message.showPictures ? qsTr("Pictures from the web are blocked so the sender can't track when you read this.")
                            : message.trackers === 1 ? qsTr("Pictures are showing. 1 tracker is still blocked.")
                            : message.trackers > 1 ? qsTr("Pictures are showing. %1 trackers are still blocked.").arg(message.trackers)
                            : qsTr("Pictures are showing. The sender can tell you opened this.")
                    }
                    UI.LinkButton {
                        visible: !message.showPictures
                        text: qsTr("Show pictures")
                        size: 13
                        onClicked: message.showPictures = true
                    }
                    // Outlook's safe senders: this sender, or everyone at
                    // their domain, without asking again.
                    CommandButton {
                        visible: message.fromAddress.indexOf("@") > 0
                        implicitHeight: 26
                        implicitWidth: 26
                        iconOnly: true
                        iconName: "chevron-down"
                        tip: qsTr("More actions")
                        menu: picturesMenu
                    }
                }

                UI.Menu {
                    id: picturesMenu
                    entries: message.picturesTrusted
                        ? [{ text: qsTr("Stop always showing pictures from %1").arg(message.fromAddress), run: () => message.distrustPictures() }]
                        : [{ text: qsTr("Always show pictures from %1").arg(message.fromAddress), run: () => message.trustPictures(false) },
                           { text: qsTr("Always show pictures from %1").arg(message.senderDomain), run: () => message.trustPictures(true) }]
                }
            }

            Flow {
                visible: message.attachments.length > 0
                Layout.fillWidth: true
                Layout.leftMargin: 14
                Layout.rightMargin: 14
                Layout.topMargin: 12
                spacing: 8

                Repeater {
                    model: message.attachments

                    delegate: Rectangle {
                        id: tile
                        required property var modelData
                        width: 250
                        height: 52
                        radius: UI.Style.radiusXs
                        color: tileMouse.containsMouse ? UI.Style.surfaceHover : "transparent"
                        border.width: 1
                        border.color: UI.Style.borderSubtle

                        MouseArea {
                            id: tileMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onDoubleClicked: message.openAttachment(tile.modelData.index)
                            onClicked: attachmentMenu.popup()
                        }

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 12
                            anchors.rightMargin: 10
                            spacing: 10

                            Rectangle {
                                implicitWidth: 34
                                implicitHeight: 34
                                radius: UI.Style.radiusXs
                                color: UI.Style.successSoft

                                MailIcon {
                                    anchors.centerIn: parent
                                    name: tile.modelData.type.startsWith("image/") ? "picture" : "file"
                                    size: 18
                                    color: UI.Style.success
                                }
                            }
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 0
                                UI.Label {
                                    Layout.fillWidth: true
                                    text: tile.modelData.name
                                    size: 13
                                    elide: Text.ElideMiddle
                                }
                                UI.Label {
                                    text: tile.modelData.size
                                    size: 11.5
                                    color: UI.Style.inkMuted
                                }
                            }
                            MailIcon {
                                name: "chevron-down"
                                size: 14
                                color: UI.Style.inkMuted
                            }
                        }

                        UI.Menu {
                            id: attachmentMenu
                            entries: [
                                { text: qsTr("Open"), run: () => message.openAttachment(tile.modelData.index) },
                                { text: qsTr("Save to Downloads"), run: () => message.saveAttachment(tile.modelData.index) },
                                { separator: true },
                                { text: qsTr("Save all to Downloads"), enabled: message.attachments.length > 1, run: () => message.saveAllAttachments() }
                            ]
                        }
                    }
                }
            }

            Item {
                Layout.fillWidth: true
                implicitHeight: 20
            }
        }

        // Something to look at once the wait is long enough to notice: the
        // shape of a message, pulsing, until the real one is in.
        Column {
            id: skeleton
            x: 26
            y: header.height
            width: Math.min(flick.width - 52, 560)
            spacing: 12
            visible: opacity > 0
            opacity: message.slow && !message.ready ? 1 : 0
            Behavior on opacity {
                NumberAnimation {
                    duration: UI.Style.motionFast
                    easing: UI.Style.easeOut
                }
            }

            Repeater {
                model: [1, 0.92, 0.97, 0.6, 0.85]
                delegate: Rectangle {
                    required property real modelData
                    width: skeleton.width * modelData
                    height: 12
                    radius: 6
                    color: UI.Style.surfaceRaised
                    opacity: pulse.value
                }
            }

            QtObject {
                id: pulse
                property real value: 1
            }
            SequentialAnimation {
                running: skeleton.visible && !UI.Style.reducedMotion
                loops: Animation.Infinite
                NumberAnimation {
                    target: pulse
                    property: "value"
                    from: 1
                    to: 0.45
                    duration: 600
                    easing.type: Easing.InOutSine
                }
                NumberAnimation {
                    target: pulse
                    property: "value"
                    from: 0.45
                    to: 1
                    duration: 600
                    easing.type: Easing.InOutSine
                }
            }
        }

        // Designed mail sits on white paper, as its sender saw it.
        Rectangle {
            visible: message.paper && !pane.darkSheet && html.contentHeight > 0
            opacity: pane.bodyOpacity
            x: 14
            y: header.height - 6
            width: flick.width - 28
            height: html.contentHeight + 32
            radius: UI.Style.radiusSm
            color: "#ffffff"
        }

        // The message itself. It stays in view while the pane scrolls and
        // draws the part of the message that is on screen.
        HtmlView {
            id: html
            readonly property real bodyTop: header.height + (paper ? 10 : 0)
            x: paper ? 30 : 26
            width: Math.min(flick.width - x * 2, message.paper ? 100000 : 680)
            y: Math.max(bodyTop, flick.contentY)
            height: Math.max(0, flick.height - Math.max(0, bodyTop - flick.contentY))
            contentY: Math.max(0, flick.contentY - bodyTop)
            opacity: pane.bodyOpacity
            message: message
            html: message.html
            paper: message.paper && !pane.darkSheet
            darken: message.paper && pane.darkSheet
            surfaceColor: Qt.tint(UI.Style.windowOpaque, UI.Style.surfaceRest)
            allowRemote: message.showPictures
            textColor: UI.Style.ink
            linkColor: UI.Style.accent
            quoteColor: UI.Style.inkMuted
            selectionColor: Qt.rgba(UI.Style.accent.r, UI.Style.accent.g, UI.Style.accent.b, html.paper ? 0.28 : 0.36)
            fontSize: 14.5 * UI.Style.textScale * MailPrefs.textScale
            onLinkActivated: function (url) {
                pane.openLink(url);
            }
            onContextRequested: function (link, x, y) {
                bodyMenu.link = link;
                bodyMenu.popup(html, x, y);
            }
        }

        // Selecting past the top or bottom scrolls the message, as on Windows.
        Timer {
            interval: 16
            repeat: true
            running: html.dragScroll !== 0
            onTriggered: flick.contentY = Math.max(0, Math.min(flick.contentHeight - flick.height, flick.contentY + html.dragScroll))
        }

        RowLayout {
            id: footer
            y: html.bodyTop + html.contentHeight + (html.paper ? 34 : 6)
            x: 26
            spacing: 8
            visible: pane.hasMessage
            opacity: pane.bodyOpacity

            UI.Button {
                text: qsTr("Reply")
                iconName: "back"
                size: "small"
                onClicked: pane.reply("reply")
            }
            UI.Button {
                text: qsTr("Reply all")
                size: "small"
                onClicked: pane.reply("replyAll")
            }
            UI.Button {
                text: qsTr("Forward")
                iconName: "forward"
                size: "small"
                onClicked: pane.reply("forward")
            }
        }
    }

    UI.Dialog {
        id: unsubscribeConfirm
        title: qsTr("Unsubscribe from %1?").arg(message.fromName || message.fromAddress)
        text: qsTr("Mail will ask the sender to take you off this mailing list.")
        buttons: [
            UI.Button {
                kind: "primary"
                text: qsTr("Unsubscribe")
                onClicked: {
                    message.unsubscribe();
                    unsubscribeConfirm.close();
                }
            },
            UI.Button {
                text: qsTr("Cancel")
                onClicked: unsubscribeConfirm.close()
            }
        ]
    }

    UI.Menu {
        id: bodyMenu
        property string link
        entries: [
            { text: qsTr("Copy"), icon: "copy", enabled: html.hasSelection, run: () => html.copy() },
            { text: qsTr("Select all"), run: () => html.selectAll() },
            { separator: true },
            { text: qsTr("Open link"), icon: "external", enabled: bodyMenu.link.length > 0, run: () => pane.openLink(bodyMenu.link) },
            { text: qsTr("Copy link address"), icon: "link", enabled: bodyMenu.link.length > 0, run: () => message.copyToClipboard(bodyMenu.link.replace(/^mailto:/, "")) },
            { separator: true },
            { text: qsTr("Copy the message's text"), icon: "copy", run: () => message.copyText() }
        ]
    }

    // Stays put while the message scrolls under it, on the pane's own
    // colour so text never shows through.
    Rectangle {
        visible: pane.showBack
        x: 10
        y: 10
        width: 38
        height: 36
        radius: UI.Style.radiusSm
        color: UI.Style.windowOpaque
        z: 5

        UI.IconButton {
            anchors.centerIn: parent
            iconName: "back"
            tip: qsTr("Back to the list")
            onClicked: pane.back()
        }
    }

    // Where a link really goes, before it is clicked.
    Rectangle {
        visible: html.hoveredLink.length > 0
        anchors.left: parent.left
        anchors.bottom: parent.bottom
        anchors.margins: 8
        width: Math.min(linkText.implicitWidth + 16, parent.width - 16)
        height: 26
        radius: UI.Style.radiusXs
        color: UI.Style.windowOpaque
        border.width: 1
        border.color: UI.Style.borderMenu

        UI.Label {
            id: linkText
            anchors.fill: parent
            anchors.leftMargin: 8
            anchors.rightMargin: 8
            verticalAlignment: Text.AlignVCenter
            text: html.hoveredLink
            size: 12
            elide: Text.ElideMiddle
        }
    }
}
