// A Windows 11 scroll bar: a thin line that widens under the mouse.
import QtQuick
import QtQuick.Templates as T

T.ScrollBar {
    id: control

    implicitWidth: Math.max(implicitBackgroundWidth + leftInset + rightInset,
                            implicitContentWidth + leftPadding + rightPadding)
    implicitHeight: Math.max(implicitBackgroundHeight + topInset + bottomInset,
                             implicitContentHeight + topPadding + bottomPadding)

    readonly property bool wide: hovered || pressed
    padding: wide ? 3 : 5
    visible: policy !== T.ScrollBar.AlwaysOff
    minimumSize: orientation === Qt.Horizontal ? height / width : width / height

    contentItem: Rectangle {
        implicitWidth: control.interactive ? 12 - 2 * control.padding : 2
        implicitHeight: control.interactive ? 12 - 2 * control.padding : 2
        radius: Math.min(width, height) / 2
        color: Qt.alpha(control.palette.windowText, control.pressed ? 0.6 : 0.45)
        opacity: 0

        states: State {
            name: "active"
            when: control.policy === T.ScrollBar.AlwaysOn || (control.active && control.size < 1.0)
            PropertyChanges { control.contentItem.opacity: 1 }
        }
        transitions: Transition {
            from: "active"
            SequentialAnimation {
                PauseAnimation { duration: 600 }
                NumberAnimation { target: control.contentItem; duration: 200; property: "opacity"; to: 0 }
            }
        }
    }

    background: Rectangle {
        implicitWidth: 12
        implicitHeight: 12
        radius: 6
        color: Qt.alpha(control.palette.window, 0.85)
        opacity: control.wide && control.size < 1.0 ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: 120 } }
    }
}
