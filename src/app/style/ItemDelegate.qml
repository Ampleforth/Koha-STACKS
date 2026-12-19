// A row in a Windows 11 list: a soft fill on hover, and an accent bar at the
// left of the highlighted row.
import QtQuick
import QtQuick.Controls.impl
import QtQuick.Templates as T

T.ItemDelegate {
    id: control

    implicitWidth: Math.max(implicitBackgroundWidth + leftInset + rightInset,
                            implicitContentWidth + leftPadding + rightPadding)
    implicitHeight: Math.max(implicitBackgroundHeight + topInset + bottomInset,
                             implicitContentHeight + topPadding + bottomPadding,
                             implicitIndicatorHeight + topPadding + bottomPadding)

    padding: 8
    leftPadding: 16
    rightPadding: 12
    spacing: 10
    icon.width: 16
    icon.height: 16

    contentItem: IconLabel {
        spacing: control.spacing
        mirrored: control.mirrored
        display: control.display
        alignment: control.display === IconLabel.IconOnly || control.display === IconLabel.TextUnderIcon ? Qt.AlignCenter : Qt.AlignLeft
        icon: control.icon
        text: control.text
        font: control.font
        color: control.enabled ? control.palette.text : Qt.alpha(control.palette.text, 0.4)
    }

    background: Rectangle {
        implicitWidth: 100
        implicitHeight: 36
        x: 4
        width: parent.width - 8
        radius: 4
        color: control.down ? Qt.alpha(control.palette.text, 0.05)
             : control.highlighted || control.hovered ? Qt.alpha(control.palette.text, 0.07) : "transparent"
        Rectangle {
            visible: control.highlighted
            width: 3
            height: 16
            radius: 1.5
            anchors.verticalCenter: parent.verticalCenter
            color: control.palette.accent
        }
        Rectangle {
            visible: control.visualFocus
            anchors.fill: parent
            radius: parent.radius
            color: "transparent"
            border.width: 2
            border.color: control.palette.windowText
        }
    }
}
