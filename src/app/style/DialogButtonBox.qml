// The button band of a Windows 11 dialog: right-aligned buttons of equal
// width on the window colour, with the first accepting button in the accent.
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T

T.DialogButtonBox {
    id: control

    implicitWidth: Math.max(implicitBackgroundWidth + leftInset + rightInset,
                            (control.count === 1 ? implicitContentWidth * 2 : implicitContentWidth) + leftPadding + rightPadding)
    implicitHeight: Math.max(implicitBackgroundHeight + topInset + bottomInset,
                             implicitContentHeight + topPadding + bottomPadding)
    contentWidth: contentItem ? contentItem.contentWidth : 0

    spacing: 8
    padding: 24
    topPadding: 20
    bottomPadding: 20
    alignment: Qt.AlignRight

    delegate: Button {
        width: Math.max(implicitWidth, 110)
        highlighted: DialogButtonBox.buttonRole === DialogButtonBox.AcceptRole
                     || DialogButtonBox.buttonRole === DialogButtonBox.YesRole
    }

    contentItem: ListView {
        implicitWidth: contentWidth
        model: control.contentModel
        spacing: control.spacing
        orientation: ListView.Horizontal
        boundsBehavior: Flickable.StopAtBounds
        snapMode: ListView.SnapToItem
    }

    background: Rectangle {
        implicitHeight: 72
        x: 1
        width: parent.width - 2
        height: parent.height - 1
        bottomLeftRadius: 7
        bottomRightRadius: 7
        color: control.palette.window
        Rectangle {
            width: parent.width
            height: 1
            color: control.palette.midlight
        }
    }
}
