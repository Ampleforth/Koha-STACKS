pragma ComponentBehavior: Bound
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

    // The title, with a close button (X) at the top right as on any Windows
    // window. It cancels: the same as Cancel, No or Close.
    header: Item {
        visible: control.title
        implicitWidth: titleText.implicitWidth
        implicitHeight: titleText.implicitHeight
        Text {
            id: titleText
            width: parent.width
            text: control.title
            elide: Text.ElideRight
            leftPadding: 24
            rightPadding: 56
            topPadding: 22
            bottomPadding: 4
            font.family: control.font.family
            font.pixelSize: 20
            font.weight: Font.DemiBold
            color: control.palette.windowText
        }
        T.AbstractButton {
            id: closeButton
            objectName: "dialogCloseButton"
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.topMargin: 12
            anchors.rightMargin: 12
            width: 36
            height: 32
            focusPolicy: Qt.TabFocus
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("Close")
            onClicked: control.reject()
            background: Rectangle {
                radius: 4
                color: closeButton.pressed ? Qt.alpha(control.palette.windowText, 0.12)
                     : closeButton.hovered ? Qt.alpha(control.palette.windowText, 0.07) : "transparent"
                border.width: closeButton.visualFocus ? 2 : 0
                border.color: control.palette.accent
            }
            contentItem: Item {
                // Two thin strokes, drawn rather than a font glyph, so the X is
                // the same on every system.
                Repeater {
                    model: [45, -45]
                    Rectangle {
                        required property int modelData
                        anchors.centerIn: parent
                        width: 14
                        height: 1.5
                        antialiasing: true
                        rotation: modelData
                        color: control.palette.windowText
                    }
                }
            }
        }
    }

    footer: DialogButtonBox {
        visible: count > 0
    }

    T.Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, control.lightTheme ? 0.3 : 0.5) }
    T.Overlay.modeless: Rectangle { color: Qt.rgba(0, 0, 0, 0.12) }
}
