// A Windows 11 number box: a text box with small up and down buttons inside
// it on the right.
import QtQuick
import QtQuick.Controls.impl
import QtQuick.Templates as T

T.SpinBox {
    id: control

    implicitWidth: Math.max(implicitBackgroundWidth + leftInset + rightInset,
                            contentItem.implicitWidth + leftPadding + rightPadding)
    implicitHeight: Math.max(implicitBackgroundHeight + topInset + bottomInset,
                             implicitContentHeight + topPadding + bottomPadding)

    leftPadding: 11
    rightPadding: 2 * 26 + 6
    topPadding: 5
    bottomPadding: 6

    readonly property bool lightTheme: palette.window.hslLightness > 0.5

    validator: IntValidator {
        locale: control.locale.name
        bottom: Math.min(control.from, control.to)
        top: Math.max(control.from, control.to)
    }

    contentItem: TextInput {
        z: 2
        text: control.displayText
        font: control.font
        color: control.enabled ? control.palette.text : Qt.alpha(control.palette.text, 0.4)
        selectionColor: control.palette.highlight
        selectedTextColor: control.palette.highlightedText
        horizontalAlignment: Qt.AlignLeft
        verticalAlignment: Qt.AlignVCenter
        readOnly: !control.editable
        validator: control.validator
        inputMethodHints: control.inputMethodHints
        clip: width < implicitWidth
    }

    up.indicator: Rectangle {
        x: control.mirrored ? 4 : control.width - 2 * 26 - 2
        y: 4
        width: 26
        height: control.height - 8
        radius: 4
        color: control.up.pressed ? Qt.alpha(control.palette.text, 0.05)
             : control.up.hovered ? Qt.alpha(control.palette.text, 0.07) : "transparent"
        ColorImage {
            anchors.centerIn: parent
            width: 12
            height: 12
            sourceSize: Qt.size(24, 24)
            source: "images/chevron-up.svg"
            color: control.palette.placeholderText
            opacity: control.enabled && control.value < control.to ? 1 : 0.4
        }
    }

    down.indicator: Rectangle {
        x: control.mirrored ? 4 + 26 : control.width - 26 - 2
        y: 4
        width: 26
        height: control.height - 8
        radius: 4
        color: control.down.pressed ? Qt.alpha(control.palette.text, 0.05)
             : control.down.hovered ? Qt.alpha(control.palette.text, 0.07) : "transparent"
        ColorImage {
            anchors.centerIn: parent
            width: 12
            height: 12
            sourceSize: Qt.size(24, 24)
            source: "images/chevron-down.svg"
            color: control.palette.placeholderText
            opacity: control.enabled && control.value > control.from ? 1 : 0.4
        }
    }

    background: Rectangle {
        implicitWidth: 120
        implicitHeight: 32
        radius: 4
        readonly property bool typing: control.contentItem.activeFocus
        color: typing ? (control.lightTheme ? "#ffffff" : Qt.darker(control.palette.base, 1.12))
             : control.hovered && control.enabled ? Qt.tint(control.palette.base, control.lightTheme ? "#06000000" : "#08ffffff")
             : control.palette.base
        border.color: control.palette.midlight
        Rectangle {
            x: 2
            width: parent.width - 4
            height: parent.typing ? 2 : 1
            anchors.bottom: parent.bottom
            color: parent.typing ? control.palette.accent : control.enabled ? control.palette.mid : "transparent"
        }
    }
}
