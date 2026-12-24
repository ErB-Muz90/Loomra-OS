pragma Singleton

import QtQuick

// The savers, in the order Settings lists them: each one's id (as written to
// wildosrc), name and the file that draws it.
QtObject {
    readonly property var list: [
        { id: "wallpapers", name: qsTr("Wallpapers"), file: "WallpapersSaver.qml",
          description: qsTr("A slow drift across the wallpapers that come with Loomra OS, each one fading into the next.") },
        { id: "wild", name: qsTr("Loomra OS"), file: "WildSaver.qml",
          description: qsTr("The W in glass, standing on a grid that runs to the horizon. Points of light lap its outline, and every so often the whole mark lights up.") },
        { id: "aurora", name: qsTr("Aurora"), file: "AuroraSaver.qml",
          description: qsTr("Soft colour that moves like light through fog.") },
        { id: "mist", name: qsTr("Mist"), file: "MistSaver.qml",
          description: qsTr("Pale colour drifting on a near-white screen, for rooms and themes where a black screen looks wrong.") },
        { id: "matrix", name: qsTr("Matrix"), file: "MatrixSaver.qml",
          description: qsTr("Falling green code.") },
        { id: "hive", name: qsTr("Hive"), file: "HiveSaver.qml",
          description: qsTr("A honeycomb of moving colour with the PC's temperatures in the middle, as on Cooler's Hive face.") },
        { id: "warp", name: qsTr("Warp"), file: "WarpSaver.qml",
          description: qsTr("Beams of light flying out from a dark centre, as on the Overclock theme's Warp wallpaper.") },
        { id: "pictures", name: qsTr("Your pictures"), file: "PicturesSaver.qml",
          description: qsTr("The same slow drift as Wallpapers, through a folder of your own pictures.") },
        { id: "blank", name: qsTr("Blank"), file: "BlankSaver.qml",
          description: qsTr("A black screen.") }
    ]

    function find(id: string): var {
        return list.find(s => s.id === id) || list[0];
    }
}
