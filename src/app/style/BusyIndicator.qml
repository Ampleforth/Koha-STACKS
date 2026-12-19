// A Windows 11 progress ring: an accent arc going round.
import QtQuick
import QtQuick.Shapes
import QtQuick.Templates as T

T.BusyIndicator {
    id: control

    implicitWidth: Math.max(implicitBackgroundWidth + leftInset + rightInset,
                            implicitContentWidth + leftPadding + rightPadding)
    implicitHeight: Math.max(implicitBackgroundHeight + topInset + bottomInset,
                             implicitContentHeight + topPadding + bottomPadding)

    padding: 2

    contentItem: Item {
        implicitWidth: 28
        implicitHeight: 28
        opacity: control.running ? 1 : 0
        visible: opacity > 0
        Behavior on opacity { OpacityAnimator { duration: 200 } }

        Shape {
            id: ring
            anchors.fill: parent
            preferredRendererType: Shape.CurveRenderer
            readonly property real stroke: Math.max(2, Math.round(width / 10))
            ShapePath {
                strokeColor: control.palette.accent
                strokeWidth: ring.stroke
                fillColor: "transparent"
                capStyle: ShapePath.RoundCap
                PathAngleArc {
                    centerX: ring.width / 2
                    centerY: ring.height / 2
                    radiusX: ring.width / 2 - ring.stroke
                    radiusY: ring.height / 2 - ring.stroke
                    startAngle: -90
                    sweepAngle: 110
                }
            }
            RotationAnimator on rotation {
                from: 0
                to: 360
                duration: 1100
                loops: Animation.Infinite
                running: control.running && ring.visible
            }
        }
    }
}
