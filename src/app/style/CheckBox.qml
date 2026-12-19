// A Windows 11 check box: a rounded square, filled with the accent and a
// tick when checked.
import QtQuick
import QtQuick.Controls.impl
import QtQuick.Templates as T

T.CheckBox {
    id: control

    implicitWidth: Math.max(implicitBackgroundWidth + leftInset + rightInset,
                            implicitContentWidth + leftPadding + rightPadding)
    implicitHeight: Math.max(implicitBackgroundHeight + topInset + bottomInset,
                             implicitContentHeight + topPadding + bottomPadding,
                             implicitIndicatorHeight + topPadding + bottomPadding)

    padding: 4
    spacing: 8

    readonly property bool lightTheme: palette.window.hslLightness > 0.5
    readonly property bool filled: checkState !== Qt.Unchecked

    indicator: Rectangle {
        implicitWidth: 20
        implicitHeight: 20
        x: control.text ? (control.mirrored ? control.width - width - control.rightPadding : control.leftPadding)
                        : control.leftPadding + (control.availableWidth - width) / 2
        y: control.topPadding + (control.availableHeight - height) / 2
        radius: 4
        color: {
            if (control.filled) {
                if (!control.enabled)
                    return Qt.alpha(control.palette.windowText, 0.22)
                if (control.down)
                    return Qt.tint(control.palette.accent, control.lightTheme ? "#33ffffff" : "#33000000")
                if (control.hovered)
                    return Qt.tint(control.palette.accent, control.lightTheme ? "#1affffff" : "#1a000000")
                return control.palette.accent
            }
            if (control.down)
                return Qt.alpha(control.palette.windowText, 0.09)
            if (control.hovered && control.enabled)
                return Qt.alpha(control.palette.windowText, 0.06)
            return Qt.alpha(control.palette.windowText, control.lightTheme ? 0.02 : 0.1)
        }
        border.width: control.filled ? 0 : 1
        border.color: control.enabled ? control.palette.mid : Qt.alpha(control.palette.mid, 0.4)

        ColorImage {
            anchors.centerIn: parent
            width: 14
            height: 14
            sourceSize: Qt.size(28, 28)
            source: "images/check.svg"
            color: control.palette.highlightedText
            visible: control.checkState === Qt.Checked
        }
        Rectangle {
            anchors.centerIn: parent
            width: 8
            height: 1.5
            radius: 1
            color: control.palette.highlightedText
            visible: control.checkState === Qt.PartiallyChecked
        }
        Rectangle {
            visible: control.visualFocus
            anchors.fill: parent
            anchors.margins: -3
            radius: parent.radius + 3
            color: "transparent"
            border.width: 2
            border.color: control.palette.windowText
        }
    }

    contentItem: Text {
        leftPadding: control.indicator && !control.mirrored ? control.indicator.width + control.spacing : 0
        rightPadding: control.indicator && control.mirrored ? control.indicator.width + control.spacing : 0
        text: control.text
        font: control.font
        color: control.enabled ? control.palette.windowText : Qt.alpha(control.palette.windowText, 0.4)
        elide: Text.ElideRight
        verticalAlignment: Text.AlignVCenter
    }
}
