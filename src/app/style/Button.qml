// A Windows 11 button: white (or the theme's control colour) with a thin
// border and a slightly darker bottom edge; highlighted or checked buttons
// are filled with the accent, as the default button in a Windows dialog is.
import QtQuick
import QtQuick.Controls.impl
import QtQuick.Templates as T

T.Button {
    id: control

    implicitWidth: Math.max(implicitBackgroundWidth + leftInset + rightInset,
                            implicitContentWidth + leftPadding + rightPadding)
    implicitHeight: Math.max(implicitBackgroundHeight + topInset + bottomInset,
                             implicitContentHeight + topPadding + bottomPadding)

    padding: 6
    leftPadding: 12
    rightPadding: 12
    spacing: 8
    icon.width: 16
    icon.height: 16

    readonly property bool lightTheme: palette.window.hslLightness > 0.5
    readonly property bool accented: highlighted || checked

    contentItem: IconLabel {
        spacing: control.spacing
        mirrored: control.mirrored
        display: control.display
        icon: control.icon
        text: control.text
        font: control.font
        color: !control.enabled ? Qt.alpha(control.palette.buttonText, 0.4)
             : control.accented ? control.palette.highlightedText
             : control.palette.buttonText
    }

    background: Rectangle {
        implicitWidth: 88
        implicitHeight: 32
        radius: 4
        visible: !control.flat || control.accented || control.hovered || control.down
        color: {
            if (control.accented) {
                if (!control.enabled)
                    return Qt.alpha(control.palette.buttonText, 0.22)
                if (control.down)
                    return Qt.tint(control.palette.accent, control.lightTheme ? "#33ffffff" : "#33000000")
                if (control.hovered)
                    return Qt.tint(control.palette.accent, control.lightTheme ? "#1affffff" : "#1a000000")
                return control.palette.accent
            }
            if (control.flat)
                return control.down ? Qt.alpha(control.palette.buttonText, 0.05) : Qt.alpha(control.palette.buttonText, 0.07)
            if (control.down)
                return Qt.tint(control.palette.button, control.lightTheme ? "#05000000" : "#05ffffff")
            if (control.hovered && control.enabled)
                return Qt.tint(control.palette.button, control.lightTheme ? "#0a000000" : "#0fffffff")
            return control.palette.button
        }
        border.width: control.flat && !control.accented ? 0 : 1
        border.color: control.accented ? (control.enabled ? Qt.darker(control.palette.accent, 1.08) : "transparent")
                                      : control.palette.midlight

        // Windows 11 buttons are a shade darker along the bottom.
        Rectangle {
            visible: !control.flat && control.enabled && !control.down
            x: parent.radius
            width: parent.width - 2 * parent.radius
            y: parent.height - 1
            height: 1
            color: control.accented ? Qt.darker(control.palette.accent, 1.35)
                                    : Qt.tint(control.palette.midlight, Qt.alpha(control.palette.mid, 0.45))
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
}
