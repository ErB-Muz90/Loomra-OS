import QtQuick

// Text in the system font (Albert Sans unless changed in Settings) at
// Fluent's body size, 14px, scaled with the system text size. Set `size`
// to a design pixel size; it is scaled for you.
//
// A label that has to be cut short shows its whole text in a tooltip while
// the pointer rests on it, as Windows does. The tooltip is only made once
// the text no longer fits, so the many labels that always fit carry no
// hover handler at all. A label inside something with a tooltip of its own
// (a tab, a file name) sets `tipWhenTruncated: false`.
Text {
    id: label

    property real size: 14
    property bool tipWhenTruncated: true
    // What the tooltip shows, when the text drawn is marked up (a button's
    // access key underlined).
    property string tipText: text
    property Item truncatedTip: null

    // A label laid out at no width yet counts as cut short for a moment;
    // only one with room that still can't fit gets the tooltip.
    readonly property bool wantsTip: tipWhenTruncated && truncated && width > 0
    onWantsTipChanged: {
        if (wantsTip && !truncatedTip) {
            // Loaded by name when needed: Tooltip is itself made of a
            // Label, and the two files cannot name each other.
            truncatedTip = Qt.createComponent(Qt.resolvedUrl("TruncatedTip.qml")).createObject(label, { label: label });
        }
    }
    onTipWhenTruncatedChanged: {
        if (!tipWhenTruncated && truncatedTip) {
            truncatedTip.destroy();
            truncatedTip = null;
        }
    }

    color: Style.ink
    font.family: Style.fontFamily
    font.pixelSize: Style.px(size)
    // Worked out from the size, not read back from font.pixelSize: a binding
    // that reads the font runs again when it writes letterSpacing, which Qt
    // reports as a binding loop whenever the size changes (the taskbar's
    // labels change size with it).
    readonly property real trackedSize: Style.px(size)
    font.letterSpacing: Style.tracking(trackedSize)
    textFormat: Text.PlainText
    elide: Text.ElideRight
    maximumLineCount: wrapMode === Text.NoWrap ? 1 : 0
    verticalAlignment: Text.AlignVCenter
}
