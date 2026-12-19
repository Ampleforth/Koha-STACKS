// One of a row of views over the same list (Missing, Problems…): the chosen
// one is underlined in the accent, like the tabs of an Office ribbon.
import QtQuick
import QtQuick.Controls

Button {
    id: segment
    flat: true
    implicitHeight: 34
    leftPadding: 10
    rightPadding: 10
    contentItem: Label {
        text: segment.text
        color: segment.checked ? backend.colors.text : backend.colors.secondary
        font.weight: segment.checked ? Font.DemiBold : Font.Normal
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
    }
    background: Rectangle {
        radius: 4
        color: segment.down ? Qt.alpha(backend.colors.text, 0.05)
             : segment.hovered ? Qt.alpha(backend.colors.text, 0.06) : "transparent"
        Rectangle {
            visible: segment.checked
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            width: Math.min(parent.width - 16, 32)
            height: 3
            radius: 1.5
            color: backend.colors.accent
        }
        Rectangle {
            visible: segment.visualFocus
            anchors.fill: parent
            radius: parent.radius
            color: "transparent"
            border.width: 2
            border.color: backend.colors.text
        }
    }
}
