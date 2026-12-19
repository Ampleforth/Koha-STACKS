// A Windows 11 progress bar: an accent line over a hairline track.
import QtQuick
import QtQuick.Templates as T

T.ProgressBar {
    id: control

    implicitWidth: Math.max(implicitBackgroundWidth + leftInset + rightInset,
                            implicitContentWidth + leftPadding + rightPadding)
    implicitHeight: Math.max(implicitBackgroundHeight + topInset + bottomInset,
                             implicitContentHeight + topPadding + bottomPadding)

    contentItem: Item {
        implicitWidth: 200
        implicitHeight: 4
        clip: true

        Rectangle {
            visible: !control.indeterminate
            width: control.visualPosition * parent.width
            height: parent.height
            radius: 2
            color: control.palette.accent
        }

        Rectangle {
            id: runner
            visible: control.indeterminate
            width: parent.width * 0.35
            height: parent.height
            radius: 2
            color: control.palette.accent
            XAnimator on x {
                from: -runner.width
                to: runner.parent.width
                duration: 1400
                loops: Animation.Infinite
                running: control.indeterminate && control.visible
            }
        }
    }

    background: Rectangle {
        implicitWidth: 200
        implicitHeight: 4
        y: (control.height - height) / 2
        height: 1
        color: control.palette.mid
    }
}
