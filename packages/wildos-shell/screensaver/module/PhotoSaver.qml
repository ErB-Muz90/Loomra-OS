import QtQuick
import WildOS.ScreenSavers

// Wallpapers and Your pictures: a slow drift across each picture, zooming in
// a little and panning, the next fading in over it, as Wallpapers does on
// the board. Only the two pictures on screen are held in memory, each
// decoded at the screen's size.
SaverBase {
    id: saver

    // "wallpapers" (every Loomra OS wallpaper or the one in use) or "folder".
    property string kind: "wallpapers"

    readonly property real every: Math.max(10, option("interval", 60))
    readonly property real fade: 2.2
    readonly property int count: list.pictures.length
    readonly property int step: Math.floor(time / every)

    PictureList {
        id: list
        // Until a folder is chosen, Your pictures drifts through the
        // wallpapers rather than showing nothing.
        source: saver.kind === "folder" && saver.option("folder", "") !== "" ? "folder"
              : saver.kind !== "folder" && saver.option("pictures", "all") === "current" ? "current" : "wallpapers"
        folder: saver.option("folder", "")
        screenSize: Qt.size(saver.small ? 480 : Math.round(saver.width), saver.small ? 270 : Math.round(saver.height))
    }

    Rectangle {
        anchors.fill: parent
        color: "black"
    }

    // Two slots, the even steps' picture in one and the odd steps' in the
    // other, so a picture loads once and stays while it is shown.
    Repeater {
        model: 2

        Image {
            id: slot
            required property int index
            // The step this slot shows: the current one, or the next while
            // it fades in.
            readonly property int shown: (saver.step % 2 === index) ? saver.step : saver.step + 1
            readonly property real u: saver.time - (shown * saver.every - saver.fade)
            readonly property real progress: Math.max(0, u) / (saver.every + saver.fade)
            readonly property real cover: implicitWidth > 0 ? Math.max(saver.width / implicitWidth, saver.height / implicitHeight) : 1
            readonly property real zoom: 1.07 + 0.12 * progress
            readonly property int direction: shown % 2 ? 1 : -1
            readonly property real pan: progress * 2 - 1

            visible: saver.count > 0 && u >= 0
            z: shown === saver.step ? 0 : 1
            opacity: shown === saver.step ? 1 : Math.max(0, Math.min(1, u / saver.fade))
            source: saver.count > 0 ? list.pictures[((shown % saver.count) + saver.count) % saver.count] : ""
            // Decoded to cover the screen with room for the zoom, no larger.
            fillMode: Image.PreserveAspectCrop
            sourceSize: Qt.size(list.screenSize.width * 1.25, list.screenSize.height * 1.25)
            asynchronous: true
            smooth: true
            mipmap: saver.small
            width: implicitWidth * cover * zoom
            height: implicitHeight * cover * zoom
            x: (saver.width - width) / 2 + direction * pan * (width - saver.width) * 0.4
            y: (saver.height - height) / 2 + pan * (height - saver.height) * 0.25
        }
    }

    SaverClock {
        anchors.fill: parent
        visible: saver.option("clock", true) && !saver.small
    }
}
