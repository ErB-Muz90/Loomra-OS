import QtQuick

// Fluent's list motion for a ListView: a new row fades in while rising 8px
// into place (167ms, decelerate), and the rows that make room for it, or
// close the gap one leaves, slide there (167ms, standard). Nothing moves
// with reduced motion. Each list needs its own:
//   ListView {
//       UI.ListTransitions { id: motion }
//       add: motion.add
//       displaced: motion.displaced
//       move: motion.move
//   }
QtObject {
    readonly property Transition add: Transition {
        id: adding
        enabled: !Style.reducedMotion
        NumberAnimation {
            property: "opacity"
            from: 0
            to: 1
            duration: Style.motionFast
            easing: Style.easeDecelerate
        }
        NumberAnimation {
            property: "y"
            from: adding.ViewTransition.destination.y + Style.travelSmall
            to: adding.ViewTransition.destination.y
            duration: Style.motionFast
            easing: Style.easeDecelerate
        }
    }

    readonly property Transition displaced: Transition {
        enabled: !Style.reducedMotion
        NumberAnimation {
            properties: "x,y"
            duration: Style.motionFast
            easing: Style.easeStandard
        }
        // A row whose arrival was cut short by this still ends fully drawn.
        NumberAnimation {
            property: "opacity"
            to: 1
            duration: Style.motionFast
        }
    }

    readonly property Transition move: Transition {
        enabled: !Style.reducedMotion
        NumberAnimation {
            properties: "x,y"
            duration: Style.motionFast
            easing: Style.easeStandard
        }
        NumberAnimation {
            property: "opacity"
            to: 1
            duration: Style.motionFast
        }
    }
}
