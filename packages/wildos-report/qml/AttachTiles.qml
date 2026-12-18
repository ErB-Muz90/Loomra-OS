pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts

// The report zip, and any videos beside it, as tiles to drag into GitHub.
// `comment` once the issue is up: the description can't take it any more,
// a new comment can.
ColumnLayout {
    id: tiles

    property url zipUrl
    property string zipName
    property var videoUrls: []
    property var videoNames: []
    property bool comment: false

    Layout.fillWidth: true
    spacing: 8

    FileTile {
        url: tiles.zipUrl
        name: tiles.zipName
        hint: tiles.comment ? qsTr("Drag this into a comment on the issue") : qsTr("Drag this into the description box")
    }
    Repeater {
        model: tiles.videoNames

        // The zip has the video too, but GitHub only plays one dragged in
        // on its own.
        delegate: FileTile {
            required property string modelData
            required property int index

            url: tiles.videoUrls[index] ?? ""
            name: modelData
            iconName: "video"
            hint: qsTr("Drag this in too, to play the video on the issue")
        }
    }
}
