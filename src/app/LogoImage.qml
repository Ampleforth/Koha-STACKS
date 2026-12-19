// The library's logo at a set height, as wide as its own shape makes it, so
// square and wide logos both fit. Only an extremely wide one stops at
// maxWidth (and shrinks to fit it). Nothing shows without a logo.
import QtQuick

Item {
    id: logo
    property url source
    property real logoHeight: 64
    property real maxWidth: 100000
    readonly property bool loaded: image.status === Image.Ready && image.implicitHeight > 0
    implicitHeight: loaded ? logoHeight : 0
    implicitWidth: loaded ? Math.min(maxWidth, logoHeight * image.implicitWidth / image.implicitHeight) : 0
    visible: loaded

    Image {
        id: image
        anchors.fill: parent
        source: logo.source
        fillMode: Image.PreserveAspectFit
        // Drawn at the height it's shown at, so SVGs stay sharp.
        sourceSize.height: Math.ceil(logo.logoHeight * Math.max(1, Screen.devicePixelRatio))
        smooth: true
        mipmap: true
    }
}
