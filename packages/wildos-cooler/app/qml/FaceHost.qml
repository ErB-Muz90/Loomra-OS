import QtQuick
import WildOS.Cooler
import WildOS.Cooler.Faces
import WildOS.UI as UI

// A face from WildOS.Cooler.Faces at this item's size. Only FacePreview
// loads this file, and only when that module is built into the window.
Item {
    id: host

    property alias faceId: view.faceId
    property alias time: view.time
    property alias readings: view.readings
    property alias showMark: view.showMark
    property alias moving: view.moving
    // "Use my theme colours", with the theme's accent and whether that is
    // Glacier. Which colours a face then gets is the faces' own rule.
    property bool useTheme: false
    property color accent
    property bool glacier: true

    FaceView {
        id: view
        anchors.fill: parent
        themeColours: host.useTheme ? Faces.themeColours(host.accent, host.glacier) : null
        // The ring colour from the Screen page, or the theme's accent at
        // both ends with the Theme blend chosen.
        ringFrom: CoolerApp.ringTheme ? host.accent : CoolerApp.ringFrom
        ringTo: CoolerApp.ringTheme ? host.accent : CoolerApp.ringTo
        hotRed: CoolerApp.turnRedWhenHot
        timeFormat: /a/i.test(UI.TimeFormat.shortFormat.replace(/'[^']*'/g, "")) ? "h:mm" : "HH:mm"
        // The regional long date without its year, and no comma after the
        // weekday, as the taskbar clock writes it.
        dateFormat: Qt.locale(UI.RegionFormat.time).dateFormat(Locale.LongFormat).replace(/[,.\s]*y+[.年]?/, "").trim().replace(/^dddd, d MMMM$/, "dddd d MMMM")
        pictureFolder: CoolerApp.pictureFolder
        // Each picture shows the way it is set, asked again whenever any
        // picture's options change (the three below say when).
        readonly property var options: {
            CoolerApp.pictureFit;
            CoolerApp.pictureReading;
            CoolerApp.pictureDim;
            return view.isPicture ? CoolerApp.pictureOptions(view.faceId) : null;
        }
        pictureFit: options ? options.fit : "fill"
        pictureReading: options ? options.reading : "one"
        pictureDim: options ? options.dim : true
    }
}
