// A small status tag: tinted text on a faint tint of the same colour.
import QtQuick
import QtQuick.Controls

Rectangle {
    property alias text: chipLabel.text
    property color tint: backend.colors.accent
    implicitWidth: chipLabel.implicitWidth + 16
    implicitHeight: chipLabel.implicitHeight + 6
    radius: 4
    color: Qt.alpha(tint, backend.colors.light ? 0.1 : 0.16)
    border.color: Qt.alpha(tint, 0.35)
    Label {
        id: chipLabel
        anchors.centerIn: parent
        color: parent.tint
        font.pixelSize: 12
        font.weight: Font.DemiBold
    }
}
