// A choice in a list of pages or views, as in Windows 11's Settings: the
// chosen one has a soft fill and an accent bar at its left.
import QtQuick
import QtQuick.Controls

Button {
    id: tab
    flat: true
    checkable: false
    implicitHeight: 36
    leftPadding: 16
    rightPadding: 14
    contentItem: Label {
        text: tab.text
        color: backend.colors.text
        font.weight: tab.checked ? Font.DemiBold : Font.Normal
        horizontalAlignment: Text.AlignLeft
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }
    background: Rectangle {
        radius: 4
        color: tab.down ? Qt.alpha(backend.colors.text, 0.05)
             : tab.checked || tab.hovered ? Qt.alpha(backend.colors.text, 0.06) : "transparent"
        Rectangle {
            visible: tab.checked
            width: 3
            height: 16
            radius: 1.5
            anchors.verticalCenter: parent.verticalCenter
            color: backend.colors.accent
        }
        Rectangle {
            visible: tab.visualFocus
            anchors.fill: parent
            radius: parent.radius
            color: "transparent"
            border.width: 2
            border.color: backend.colors.text
        }
    }
}
