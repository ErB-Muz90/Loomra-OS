import QtQuick
import WildOS.UI as UI

// A sender's initials in a coloured circle. The colour comes from the
// address, so the same person always looks the same. The fills are flat
// and soft with the initials in a deep shade of the same hue, as Outlook's
// avatars are, so every colour reads. With an image (a contact's photo or
// the company's logo, already round, from SenderImages) the picture fades
// in over them once it has loaded; until then, or if it can't be read, the
// initials stay.
Rectangle {
    id: badge

    property string initials
    property string image
    property int colourIndex: 0
    property real size: 32

    // [light fill, light initials, dark fill, dark initials]
    readonly property var swatches: [
        ["#fbd9d3", "#9a2c1c", "#6b2a22", "#ffd6cf"], ["#d3e8fb", "#12558f", "#1f4466", "#cfe6ff"],
        ["#d3f0dc", "#1d6b3c", "#1f4a30", "#cdf3d9"], ["#fbe8c4", "#7a4b00", "#5c4214", "#ffe5b0"],
        ["#e6dbfb", "#5531a8", "#3f2d6b", "#e5d9ff"], ["#fbd9e7", "#9b1f57", "#66223f", "#ffd3e5"],
        ["#ccede8", "#0f625a", "#1b4a45", "#c8f1ec"], ["#dde2ec", "#3b4760", "#353d4d", "#dbe2f0"]
    ]
    readonly property var swatch: swatches[Math.abs(colourIndex) % swatches.length]

    width: size
    height: size
    radius: size / 2
    color: UI.Style.dark ? swatch[2] : swatch[0]

    Text {
        anchors.centerIn: parent
        visible: picture.opacity < 1
        text: badge.initials
        color: UI.Style.dark ? badge.swatch[3] : badge.swatch[1]
        font.family: UI.Style.fontFamily
        font.letterSpacing: UI.Style.tracking(Math.round(badge.size * 0.375))
        font.pixelSize: Math.round(badge.size * 0.375)
        font.weight: UI.Style.weightSemiBold
    }

    Image {
        id: picture
        anchors.fill: parent
        // A row reused while scrolling fades its new picture in rather than
        // swapping it in a frame after the initials.
        opacity: status === Image.Ready ? 1 : 0
        visible: opacity > 0
        Behavior on opacity {
            enabled: picture.status === Image.Ready
            NumberAnimation { duration: UI.Style.quickDuration; easing: UI.Style.easeOut }
        }
        source: badge.image
        sourceSize: Qt.size(96, 96)
        asynchronous: true
        smooth: true
        mipmap: true
    }

    // Keeps a white logo circle from melting into a white list.
    Rectangle {
        anchors.fill: parent
        visible: picture.visible
        opacity: picture.opacity
        radius: width / 2
        color: "transparent"
        border.width: 1
        border.color: UI.Style.borderSubtle
    }
}
