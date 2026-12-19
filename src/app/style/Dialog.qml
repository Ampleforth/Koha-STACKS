// A Windows 11 dialog: title and content on the panel colour, and the buttons
// in a grey band along the bottom.
import QtQuick
import QtQuick.Templates as T

T.Dialog {
    id: control

    implicitWidth: Math.max(implicitBackgroundWidth + leftInset + rightInset,
                            contentWidth + leftPadding + rightPadding,
                            implicitHeaderWidth,
                            implicitFooterWidth)
    implicitHeight: Math.max(implicitBackgroundHeight + topInset + bottomInset,
                             contentHeight + topPadding + bottomPadding
                             + (implicitHeaderHeight > 0 ? implicitHeaderHeight + spacing : 0)
                             + (implicitFooterHeight > 0 ? implicitFooterHeight + spacing : 0))

    padding: 24
    topPadding: 12
    bottomPadding: 20

    readonly property bool lightTheme: palette.window.hslLightness > 0.5

    background: Rectangle {
        radius: 8
        color: control.palette.base
        border.color: control.palette.midlight
        Rectangle {
            z: -1
            anchors.fill: parent
            anchors.margins: -1
            anchors.topMargin: 2
            anchors.bottomMargin: -8
            radius: 10
            color: Qt.rgba(0, 0, 0, control.lightTheme ? 0.08 : 0.35)
        }
    }

    header: Text {
        text: control.title
        visible: control.title
        elide: Text.ElideRight
        leftPadding: 24
        rightPadding: 24
        topPadding: 22
        bottomPadding: 4
        font.family: control.font.family
        font.pixelSize: 20
        font.weight: Font.DemiBold
        color: control.palette.windowText
    }

    footer: DialogButtonBox {
        visible: count > 0
    }

    T.Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, control.lightTheme ? 0.3 : 0.5) }
    T.Overlay.modeless: Rectangle { color: Qt.rgba(0, 0, 0, 0.12) }
}
