// A titled group of settings, as a card.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: group
    default property alias content: groupContent.data
    property string title
    Layout.fillWidth: true
    implicitHeight: groupContent.implicitHeight + 28
    color: Qt.tint(backend.colors.surface, Qt.alpha(backend.colors.text, 0.015))
    radius: 8
    border.color: backend.colors.grid
    ColumnLayout {
        id: groupContent
        anchors.fill: parent
        anchors.margins: 14
        spacing: 8
        Label { text: group.title; font.weight: Font.DemiBold; visible: text.length > 0 }
    }
}
