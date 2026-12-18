import QtQuick

// One face by its id, at whatever size this item is given: one of Faces,
// or "picture:FILE" for a picture in pictureFolder. An id that is neither
// shows nothing.
Item {
    id: view

    property string faceId: "liquid"
    property real time: 0
    property var readings: null
    property bool showMark: true
    property var themeColours: null
    property bool circular: true
    property color ringFrom: "#7fd0ff"
    property color ringTo: "#8d7df0"
    property bool hotRed: true
    // The clock faces' time and date: the clock and date order chosen in
    // Settings, which whatever shows the view passes in. The faces are too
    // small for AM or PM, so the 12-hour clock is "h:mm".
    property string timeFormat: "HH:mm"
    property string dateFormat: "dddd d MMMM"
    // A picture of the person's own (faceId "picture:FILE"): the folder
    // their pictures are kept in, and how this one is shown.
    property url pictureFolder
    property string pictureFit: "fill"
    property string pictureReading: "one"
    property bool pictureDim: true
    // Off where a face should stand still, such as a tile not under the
    // pointer: an animated picture then shows its first frame.
    property bool moving: true

    readonly property bool isPicture: faceId.startsWith("picture:")

    readonly property bool ready: loader.status === Loader.Ready

    implicitWidth: 640
    implicitHeight: 640

    Loader {
        id: loader
        anchors.fill: parent
        source: view.isPicture ? Qt.resolvedUrl("PictureFace.qml") : Faces.source(view.faceId)
    }

    Binding { target: loader.item; property: "time"; value: view.time; when: view.ready }
    Binding { target: loader.item; property: "readings"; value: view.readings; when: view.ready }
    Binding { target: loader.item; property: "showMark"; value: view.showMark; when: view.ready }
    Binding { target: loader.item; property: "themeColours"; value: view.themeColours; when: view.ready }
    Binding { target: loader.item; property: "circular"; value: view.circular; when: view.ready }
    Binding { target: loader.item; property: "ringFrom"; value: view.ringFrom; when: view.ready }
    Binding { target: loader.item; property: "ringTo"; value: view.ringTo; when: view.ready }
    Binding { target: loader.item; property: "hotRed"; value: view.hotRed; when: view.ready }
    Binding { target: loader.item; property: "timeFormat"; value: view.timeFormat; when: view.ready && loader.item.timeFormat !== undefined }
    Binding { target: loader.item; property: "dateFormat"; value: view.dateFormat; when: view.ready && loader.item.dateFormat !== undefined }
    Binding {
        target: loader.item
        property: "picture"
        value: view.isPicture ? view.pictureFolder.toString() + "/" + view.faceId.slice(8) : ""
        when: view.ready && view.isPicture
    }
    Binding { target: loader.item; property: "fit"; value: view.pictureFit; when: view.ready && view.isPicture }
    Binding { target: loader.item; property: "overlay"; value: view.pictureReading; when: view.ready && view.isPicture }
    Binding { target: loader.item; property: "dim"; value: view.pictureDim; when: view.ready && view.isPicture }
    Binding { target: loader.item; property: "moving"; value: view.moving; when: view.ready && view.isPicture }
}
