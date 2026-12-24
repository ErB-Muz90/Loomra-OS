import QtQuick
import QtQuick.Effects
import QtQuick.Window
import WildOS.UI as UI
import WildOS.SystemDialogs
import WildOS.SystemDialogs.Backend

// A board drawn the way the artboards are, 1440 by 900 over a picture, for
// design reviews. The compositor's blur is stood in for by blurring the
// picture itself. Boards: permission (and permission-unverified,
// permission-admins, permission-wrong), security, prompts, restart-countdown
// (at a picked time and automatic, side by side), and Windows mode's
// winmode-shutdown (9.9) and winmode-devices (9.10), and installs.
Window {
    id: window

    property string board: "prompts"
    property string backdrop
    property string appIcon: Qt.application.arguments.indexOf("--icon") >= 0 ? Qt.application.arguments[Qt.application.arguments.indexOf("--icon") + 1] : ""

    readonly property bool permission: board.startsWith("permission")
    readonly property bool winmode: board.startsWith("winmode")
    readonly property bool countdown: board === "restart-countdown"

    width: 1440
    height: 900
    visible: true
    color: UI.Style.lakeNavy
    title: "Loomra OS preview"

    Image {
        id: picture
        anchors.fill: parent
        source: window.backdrop
        fillMode: Image.PreserveAspectCrop
        verticalAlignment: Image.AlignVCenter
        visible: false
    }

    MultiEffect {
        anchors.fill: parent
        source: picture
        visible: window.board !== "installs"
        blurEnabled: window.board !== "prompts"
        blur: 1.0
        blurMax: window.board === "security" ? 60 : 16
        autoPaddingEnabled: false
    }

    Rectangle {
        anchors.fill: parent
        visible: window.board !== "installs"
        color: window.permission || window.countdown ? Qt.rgba(UI.Style.scrim.r, UI.Style.scrim.g, UI.Style.scrim.b, 0.55)
             : window.winmode ? UI.Style.scrim
             : window.board === "security" ? Qt.rgba(UI.Style.wallpaperDim.r, UI.Style.wallpaperDim.g, UI.Style.wallpaperDim.b, 0.5)
             : Qt.rgba(UI.Style.scrim.r, UI.Style.scrim.g, UI.Style.scrim.b, 0.2)
    }

    PermissionCard {
        visible: window.permission
        x: 470
        y: 190
        height: implicitHeight
        Component.onCompleted: takeFocus()
    }

    Row {
        x: 120
        y: 190
        spacing: 120
        visible: window.countdown

        RestartCard {
            countdown: true
            security: true
            seconds: 108
        }

        RestartCard {
            countdown: true
            automatic: true
            seconds: 1
        }
    }

    SecurityContent {
        visible: window.board === "security"
        anchors.fill: parent
        previewHover: true
    }

    Item {
        anchors.fill: parent
        visible: window.board === "prompts"

        NotRespondingCard {
            x: 60
            y: 120
            appName: "Invoice Maker"
            iconSource: window.appIcon
        }

        BatteryCard {
            x: 540
            y: 120
            percent: 10
            minutes: 25
            saver: true
        }

        RestartCard {
            x: 1000
            y: 120
            security: true
            times: Prompts.restartTimes
        }

        WindowsModeCard {
            x: 60
            y: 440
            appName: "Invoice Maker"
            iconSource: window.appIcon
        }
    }

    // The install card over the board's backdrop, following what the
    // install service (or tools/fake-installs) reports.
    Rectangle {
        anchors.fill: parent
        visible: window.board === "installs"
        gradient: Gradient {
            GradientStop { position: 0; color: UI.Style.dark ? "#2a3350" : "#c9d6f2" }
            GradientStop { position: 0.55; color: UI.Style.dark ? "#1b2030" : "#e6e9f2" }
            GradientStop { position: 1; color: UI.Style.dark ? "#3a2c3c" : "#f0dcdc" }
        }

        InstallCard {
            x: Math.round((parent.width - width) / 2)
            y: Math.round((parent.height - height) / 2)
            height: implicitHeight
            jobs: Installs.jobs
            currentId: Installs.current
            details: Installs.details
            log: Installs.log
            onHideRequested: Installs.hide()
            onDetailsToggled: open => Installs.details = open
        }
    }

    // Board 9.9 and the right of 9.10, with the boards' captions.
    component Caption: Column {
        property string heading
        property string body
        width: 300
        spacing: 4

        UI.Label {
            text: parent.heading
            size: 15
            font.weight: UI.Style.weightSemiBold
            color: UI.Style.inkOnWallpaper
        }

        UI.Label {
            width: parent.width
            text: parent.body
            size: 13
            color: UI.Style.inkOnWallpaper
            wrapMode: Text.Wrap
            elide: Text.ElideNone
            lineHeight: 1.5
        }
    }

    Item {
        anchors.fill: parent
        visible: window.board === "winmode-shutdown"

        WindowsShutdownCard {
            x: 400
            y: 140
            apps: Prompts.info.apps || []
            reopen: Prompts.info.reopen || ""
        }

        Caption {
            x: 60; y: 160
            heading: "Shut down, restart or update"
            body: "This appears whenever a Windows app has open documents. Choosing nothing for 60 seconds takes the safe option."
        }
        Caption {
            x: 60; y: 330
            heading: "Where files are saved"
            body: "Saving in Word or Excel writes straight into your Loomra OS Documents folder, so files are never trapped inside Windows."
        }
        Caption {
            x: 1080; y: 160
            heading: "If power is lost"
            body: "Office's own AutoRecover is pointed at your Documents folder too, so a power cut loses a few minutes at most."
        }
        Caption {
            x: 1080; y: 330
            heading: "Sleep and lid close"
            body: "Windows mode simply sleeps with the PC. No dialog needed."
        }
    }

    Item {
        anchors.fill: parent
        visible: window.board === "winmode-devices"

        Caption {
            x: 800; y: 60
            width: 500
            heading: "When a call app has to use Windows mode"
            body: "Camera, microphone and speakers are passed through to Windows, with the same permission prompt as any other app."
        }

        WindowsDevicesCard {
            x: 800
            y: 150
            appName: Prompts.info.appName || ""
            cameras: Prompts.info.cameras || []
            microphones: Prompts.info.microphones || []
        }
    }

    Component.onCompleted: {
        if (board === "prompts") {
            Prompts.demo("restart");
        } else if (board === "winmode-shutdown") {
            Prompts.demo("windowsshutdown");
        } else if (board === "winmode-devices") {
            Prompts.demo("windowsdevices");
        }
    }
}
