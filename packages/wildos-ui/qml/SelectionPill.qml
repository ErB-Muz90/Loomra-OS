import QtQuick
import QtQuick.Window

// The short accent pill at the left edge of the current entry in a
// navigation list, as WinUI's NavigationView draws it. Each row holds one
// with `current` bound to whether it is the current row; when the
// selection moves, the new row's pill sets out from where the old one was,
// stretching towards its new place and then drawing up into it (250ms on
// the standard curve), so the selection travels instead of popping. A jump
// of more than three rows fades across instead, and with reduced motion
// the pill simply moves.
//
// Place it where the pill rests (x, and centred down the row); `length` is
// its height there. Rows of one list find each other within their window
// by `group`; give a second list in the same window a group of its own.
Item {
    id: pill

    property bool current: false
    property string group
    property real length: 16
    property color color: Style.accent

    // The pill's ends in its own coordinates; at rest 0 and length.
    property real upper: 0
    property real lower: length
    property bool claimed: false

    implicitWidth: 3
    implicitHeight: length

    function rest(): void {
        travel.stop();
        upper = 0;
        lower = Qt.binding(() => pill.length);
    }

    function hideNow(): void {
        claimed = true;
        fade.stop();
        bar.opacity = 0;
    }

    function fadeAway(): void {
        claimed = true;
        fade.stop();
        fade.to = 0;
        fade.start();
    }

    function appear(): void {
        fade.stop();
        fade.to = 1;
        fade.start();
    }

    onCurrentChanged: {
        if (current) {
            // The row the selection left may only hear of it after this
            // one, so the pill waits for it before setting out.
            claimed = false;
            rest();
            fade.stop();
            bar.opacity = 0;
            settle.restart();
        } else {
            settle.stop();
            claimed = false;
            SelectionTrail.leave(pill, Window.window, group, mapToItem(null, 0, upper).y, lower - upper);
            depart.restart();
        }
    }

    Component.onCompleted: bar.opacity = current ? 1 : 0

    Timer {
        id: settle
        interval: 0
        onTriggered: {
            if (!pill.current) {
                return;
            }
            const from = SelectionTrail.claim(pill.Window.window, pill.group);
            let source = null;
            try {
                source = from && from.item ? from.item : null;
            } catch (e) {
                source = null;
            }
            if (!from || Style.reducedMotion) {
                if (source) {
                    source.hideNow();
                }
                pill.rest();
                if (from) {
                    bar.opacity = 1;
                } else {
                    pill.appear();
                }
                return;
            }
            const start = pill.mapFromItem(null, 0, from.sceneY).y;
            const row = pill.parent ? Math.max(pill.parent.height, pill.length) : 34;
            if (Math.abs(start) > 3 * row) {
                if (source) {
                    source.fadeAway();
                }
                pill.rest();
                pill.appear();
                return;
            }
            if (source) {
                source.hideNow();
            }
            pill.upper = start;
            pill.lower = start + from.length;
            bar.opacity = 1;
            const down = start < 0;
            lead.edge = down ? "lower" : "upper";
            lead.to = down ? pill.length : 0;
            trail.edge = down ? "upper" : "lower";
            trail.to = down ? 0 : pill.length;
            travel.start();
        }
    }

    // The row it left: unless the next row's pill has taken over within a
    // moment, it fades.
    Timer {
        id: depart
        interval: 0
        onTriggered: {
            if (!pill.current && !pill.claimed) {
                pill.fadeAway();
            }
        }
    }

    // The leading end reaches the new row first and the trailing end
    // follows, so the pill stretches and then draws in.
    ParallelAnimation {
        id: travel

        NumberAnimation {
            id: lead
            property string edge
            targets: pill
            properties: lead.edge
            duration: Math.round(Style.motionNormal * 0.6)
            easing: Style.easeStandard
        }
        SequentialAnimation {
            PauseAnimation {
                duration: Math.round(Style.motionNormal * 0.2)
            }
            NumberAnimation {
                id: trail
                property string edge
                targets: pill
                properties: trail.edge
                duration: Math.round(Style.motionNormal * 0.8)
                easing: Style.easeStandard
            }
        }
        onFinished: pill.rest()
    }

    NumberAnimation {
        id: fade
        target: bar
        property: "opacity"
        duration: Style.motionFast
        easing: Style.easeStandard
    }

    Rectangle {
        id: bar
        y: Math.min(pill.upper, pill.lower)
        width: pill.width
        height: Math.abs(pill.lower - pill.upper)
        radius: Math.min(width, height) / 2
        color: pill.color
        visible: opacity > 0
    }
}
