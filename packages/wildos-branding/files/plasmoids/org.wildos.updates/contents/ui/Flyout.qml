pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import org.kde.ksvg as KSvg
import WildOS.UI as UI

// The updates flyout, built as the security flyout is: Plasma's theme draws
// the glass, and sizes come from the design's outer edge with the theme's
// frame margins taken off. The status banner is the Updates page's status
// card scaled to a flyout; the rows are Settings' grouped list.
FocusScope {
    id: flyout

    required property var updates

    KSvg.FrameSvgItem {
        id: frame
        imagePath: "dialogs/background"
        visible: false
    }

    readonly property real edgeLeft: frame.margins.left
    readonly property real edgeRight: frame.margins.right
    readonly property real edgeTop: frame.margins.top
    readonly property real edgeBottom: frame.margins.bottom

    readonly property real innerWidth: Metrics.flyoutWidth - 2 * (Metrics.glassBorder + Metrics.pad)
    readonly property real bodyHeight: summary.implicitHeight
    readonly property real glassHeight: 2 * Metrics.glassBorder + Metrics.pad + bodyHeight + Metrics.sectionGap + Metrics.footerHeight

    readonly property real contentWidth: Metrics.flyoutWidth - edgeLeft - edgeRight
    readonly property real contentHeight: glassHeight - edgeTop - edgeBottom

    Layout.minimumWidth: contentWidth
    Layout.preferredWidth: contentWidth
    Layout.maximumWidth: contentWidth
    Layout.minimumHeight: contentHeight
    Layout.preferredHeight: contentHeight
    Layout.maximumHeight: contentHeight
    UI.NoPopupResize {}

    focus: true

    // Sand for what needs doing: a failed check, or security fixes waiting.
    readonly property bool attention: updates.failed || (updates.ready && updates.securityCount > 0)

    Connections {
        target: flyout.updates
        function onExpandedChanged() {
            if (flyout.updates.expanded) {
                flyout.forceActiveFocus();
            }
        }
    }

    Keys.onPressed: event => {
        if (event.key === Qt.Key_Escape) {
            updates.expanded = false;
            event.accepted = true;
        }
    }

    Item {
        id: body
        x: Metrics.glassBorder + Metrics.pad - flyout.edgeLeft
        y: Metrics.glassBorder + Metrics.pad - flyout.edgeTop
        width: flyout.innerWidth
        height: flyout.bodyHeight

        ColumnLayout {
            id: summary
            width: parent.width
            spacing: Metrics.sectionGap

            // Opened by itself after a fresh install (main.qml, offered).
            UI.Label {
                visible: flyout.updates.offered
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: qsTr("Welcome to Loomra OS. Updates came out after this copy was made, so it's worth installing them now. You can also do it later from this icon.")
                size: 13
            }

            // The status banner: the icon in a filled circle, the answer in
            // the design's 18 px title and one line of why underneath.
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: Math.max(44, bannerText.implicitHeight) + 32
                radius: UI.Style.radiusLg
                color: flyout.attention ? UI.Style.warningSoft : UI.Style.accentSoft
                border.width: 1
                border.color: flyout.attention ? Qt.rgba(UI.Style.warning.r, UI.Style.warning.g, UI.Style.warning.b, 0.28) : UI.Style.accentBorder

                Rectangle {
                    id: badge
                    x: 16
                    anchors.verticalCenter: parent.verticalCenter
                    width: 44
                    height: 44
                    radius: 22
                    color: flyout.attention ? UI.Style.warning : UI.Style.accent

                    readonly property bool done: flyout.updates.phase === "current" && !flyout.updates.restartNeeded
                    // The Orbit ring while checking, downloading and
                    // installing, closing into a tick at the end; up to date,
                    // the closed ring and tick, as on Settings > Updates.
                    readonly property bool moving: flyout.updates.busy || flyout.updates.finishing

                    UI.Icon {
                        visible: !badge.moving && flyout.updates.failed
                        anchors.centerIn: parent
                        name: "warning"
                        size: 24
                        strokeWidth: 2.2
                        color: UI.Style.textOnAccent
                    }

                    // The taskbar's two-arrow icon, while updates wait.
                    UI.Glyph {
                        visible: !badge.moving && !flyout.updates.failed && !badge.done
                        anchors.centerIn: parent
                        width: 22
                        height: 22
                        path: "M3 12a9 9 0 0 1 9-9 9.75 9.75 0 0 1 6.74 2.74L21 8M21 3v5h-5M21 12a9 9 0 0 1-9 9 9.75 9.75 0 0 1-6.74-2.74L3 16M8 16H3v5"
                        strokeWidth: 2.2
                        color: UI.Style.textOnAccent
                    }

                    UI.UpdateOrbit {
                        visible: badge.moving || badge.done
                        anchors.centerIn: parent
                        width: 24
                        height: 24
                        color: UI.Style.textOnAccent
                        stage: flyout.updates.installing ? flyout.updates.stage
                            : flyout.updates.phase === "checking" ? "checking"
                            : "done"
                        stageProgress: flyout.updates.installing ? flyout.updates.stageProgress : -1
                        running: flyout.updates.phase !== "installing" || flyout.updates.working
                        settled: !flyout.updates.ranHere
                    }
                }

                ColumnLayout {
                    id: bannerText
                    anchors.left: badge.right
                    anchors.leftMargin: 16
                    anchors.right: parent.right
                    anchors.rightMargin: 16
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 4

                    UI.Label {
                        Layout.fillWidth: true
                        text: flyout.updates.title
                        size: 18
                        font.weight: UI.Style.weightSemiBold
                        wrapMode: Text.Wrap
                        elide: Text.ElideNone
                        Accessible.role: Accessible.Heading
                    }

                    UI.Label {
                        Layout.fillWidth: true
                        visible: text.length > 0
                        // The last check on its own line, as on the security
                        // flyout, so the time never wraps alone. Not while
                        // checking, when it would read as the check now running,
                        // nor after a failed one, which it would seem to contradict.
                        text: {
                            const u = flyout.updates;
                            const when = u.loaded && ["na", "checking", "error"].indexOf(u.phase) < 0 && u.number(u.status.checked) > 0
                                ? qsTr("%1.").arg(u.checkedText) : "";
                            return [u.detail, when].filter(t => t.length > 0).join("\n");
                        }
                        color: UI.Style.inkStatus
                        lineHeight: 1.3
                        wrapMode: Text.Wrap
                        elide: Text.ElideNone
                    }
                }
            }

            // Settings' grouped list: what is waiting, with Check now and
            // Install, then whether security fixes install by themselves. A
            // click anywhere else on a row opens Settings > Updates.
            UI.Card {
                visible: flyout.updates.loaded && flyout.updates.phase !== "na"
                Layout.fillWidth: true

                Column {
                    width: parent.width

                    UI.ListRow {
                        iconName: "refresh"
                        title: flyout.updates.ready ? flyout.updates.plural(flyout.updates.count, qsTr("1 update ready"), qsTr("%1 updates ready"))
                            : flyout.updates.phase === "checking" ? qsTr("Checking now")
                            : flyout.updates.phase === "installing" ? qsTr("Installing now")
                            : flyout.updates.paused ? qsTr("Updates are paused")
                            : qsTr("System updates")
                        interactive: true
                        onClicked: flyout.updates.openUpdates()

                        Row {
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 6

                            UI.Button {
                                visible: flyout.updates.phase !== "installing" && !flyout.updates.paused
                                size: "small"
                                kind: flyout.updates.ready ? "text" : "secondary"
                                text: flyout.updates.phase === "checking" ? qsTr("Checking") : flyout.updates.failed ? qsTr("Try again") : qsTr("Check now")
                                busy: flyout.updates.phase === "checking"
                                enabled: flyout.updates.canCheck
                                focusPolicy: Qt.NoFocus
                                onClicked: flyout.updates.checkNow()
                            }

                            UI.Button {
                                visible: flyout.updates.ready && !flyout.updates.paused
                                size: "small"
                                text: qsTr("Install")
                                focusPolicy: Qt.NoFocus
                                onClicked: flyout.updates.install()
                            }
                        }
                    }

                    UI.ListRow {
                        visible: flyout.updates.status.auto !== undefined
                        iconName: "shield"
                        title: qsTr("Automatic security updates")
                        description: flyout.updates.status.auto === "on"
                            ? qsTr("Security fixes install by themselves") : qsTr("Off, security fixes wait for you")
                        chevron: true
                        onClicked: flyout.updates.openUpdates()
                    }
                }
            }
        }
    }

    // The darker band along the foot, edge to edge inside the glass border,
    // as on quick settings.
    Rectangle {
        anchors.left: parent.left
        anchors.leftMargin: Metrics.glassBorder - flyout.edgeLeft
        anchors.right: parent.right
        anchors.rightMargin: Metrics.glassBorder - flyout.edgeRight
        anchors.bottom: parent.bottom
        anchors.bottomMargin: Metrics.glassBorder - flyout.edgeBottom
        height: Metrics.footerHeight
        color: UI.Style.surfaceBand
        bottomLeftRadius: Metrics.frameRadius - Metrics.glassBorder
        bottomRightRadius: Metrics.frameRadius - Metrics.glassBorder

        Rectangle {
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right
            height: 1
            color: UI.Style.tone(0.08)
        }

        UI.LinkButton {
            // The link's text lines up with the content edge above it.
            x: Metrics.pad - 4
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Open Updates settings")
            onClicked: flyout.updates.openUpdates()
        }

        // What the builds installed here changed, with links to any new
        // settings (Settings > Updates > What's new).
        UI.LinkButton {
            anchors.right: parent.right
            anchors.rightMargin: Metrics.pad - 4
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("What's new")
            onClicked: flyout.updates.openSettings("whatsnew")
        }
    }
}
