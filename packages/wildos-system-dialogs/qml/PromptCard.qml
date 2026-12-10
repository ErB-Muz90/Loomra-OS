import QtQuick
import QtQuick.Layouts
import WildOS.UI as UI

// One system prompt as SystemPrompts.dc draws them: dialog glass at radius
// 14 with a 0.12 edge and the 0 30px 80px shadow; a 40px picture beside a
// 16px title and a 13px line or two (20 / 22 padding, 16 apart); a footer
// band (rgba(9,11,15,0.18), hairline above, 12 / 22 padding) with the
// buttons at the right, the safe or main choice last. `footerStart` holds
// links at the left of the band (the install card's Show details).
Item {
    id: card

    property string title
    property string text
    property alias picture: pictureHolder.data
    property alias extra: extraColumn.data
    property alias buttons: buttonRow.data
    property alias footerStart: startRow.data
    // False leaves the picture out (the install card's shared list).
    property bool pictureShown: true
    // The space above and below the picture and words; the install card's
    // shared list sits closer to its edges.
    property int contentTopMargin: 20
    property int contentBottomMargin: 20

    implicitWidth: 440
    implicitHeight: column.implicitHeight

    UI.BoxShadow {
        id: glass
        anchors.fill: parent
        radius: UI.Style.radiusLg
        surfaceColor: UI.Style.glassDialog
        borderWidth: 1
        borderColor: UI.Style.borderGlass
        color: UI.Style.shadowFlyout
        verticalOffset: 30
        blur: 1.0
        blurMax: 64
    }

    ColumnLayout {
        id: column
        width: parent.width
        spacing: 0

        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 22
            Layout.rightMargin: 22
            Layout.topMargin: card.contentTopMargin
            Layout.bottomMargin: card.contentBottomMargin
            spacing: 16

            Item {
                id: pictureHolder
                Layout.alignment: Qt.AlignTop
                visible: card.pictureShown && children.length > 0
                implicitWidth: 40
                implicitHeight: 40
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 8

                UI.Label {
                    Layout.fillWidth: true
                    visible: card.title.length > 0
                    text: card.title
                    size: 16
                    font.weight: UI.Style.weightSemiBold
                    wrapMode: Text.Wrap
                    elide: Text.ElideNone
                    Accessible.role: Accessible.Heading
                }

                UI.Label {
                    Layout.fillWidth: true
                    visible: card.text.length > 0
                    text: card.text
                    size: 13
                    color: UI.Style.inkStatus
                    lineHeightMode: Text.FixedHeight
                    lineHeight: Math.round(UI.Style.px(13) * 1.5)
                    wrapMode: Text.Wrap
                    elide: Text.ElideNone
                }

                ColumnLayout {
                    id: extraColumn
                    Layout.fillWidth: true
                    visible: children.length > 0
                    spacing: 6
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: Math.max(buttonRow.implicitHeight, startRow.implicitHeight) + 24
            bottomLeftRadius: UI.Style.radiusLg
            bottomRightRadius: UI.Style.radiusLg
            color: UI.Style.shade(0.18, 0.04)

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                height: 1
                color: UI.Style.divider
            }

            RowLayout {
                id: startRow
                anchors.left: parent.left
                anchors.leftMargin: 22
                anchors.verticalCenter: parent.verticalCenter
                spacing: 10
            }

            RowLayout {
                id: buttonRow
                anchors.right: parent.right
                anchors.rightMargin: 22
                anchors.verticalCenter: parent.verticalCenter
                spacing: 10
            }
        }
    }
}
