// A borderless button for toolbars and icons: only a soft fill on hover.
import QtQuick
import QtQuick.Controls.impl
import QtQuick.Templates as T

T.ToolButton {
    id: control

    implicitWidth: Math.max(implicitBackgroundWidth + leftInset + rightInset,
                            implicitContentWidth + leftPadding + rightPadding)
    implicitHeight: Math.max(implicitBackgroundHeight + topInset + bottomInset,
                             implicitContentHeight + topPadding + bottomPadding)

    padding: 6
    spacing: 6
    icon.width: 16
    icon.height: 16

    contentItem: IconLabel {
        spacing: control.spacing
        mirrored: control.mirrored
        display: control.display
        icon: control.icon
        text: control.text
        font: control.font
        color: control.enabled ? control.palette.buttonText : Qt.alpha(control.palette.buttonText, 0.4)
    }

    background: Rectangle {
        implicitWidth: 32
        implicitHeight: 32
        radius: 4
        color: control.down ? Qt.alpha(control.palette.buttonText, 0.05)
             : control.checked ? Qt.alpha(control.palette.accent, 0.14)
             : control.hovered && control.enabled ? Qt.alpha(control.palette.buttonText, 0.07) : "transparent"
        Rectangle {
            visible: control.visualFocus
            anchors.fill: parent
            anchors.margins: -2
            radius: parent.radius + 2
            color: "transparent"
            border.width: 2
            border.color: control.palette.windowText
        }
    }
}
