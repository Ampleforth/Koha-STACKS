// A multi-line Windows 11 text box, drawn like TextField.
import QtQuick
import QtQuick.Controls.impl
import QtQuick.Templates as T

T.TextArea {
    id: control

    implicitWidth: Math.max(contentWidth + leftPadding + rightPadding,
                            implicitBackgroundWidth + leftInset + rightInset,
                            placeholder.implicitWidth + leftPadding + rightPadding)
    implicitHeight: Math.max(contentHeight + topPadding + bottomPadding,
                             implicitBackgroundHeight + topInset + bottomInset,
                             placeholder.implicitHeight + topPadding + bottomPadding)

    leftPadding: 11
    rightPadding: 11
    topPadding: 6
    bottomPadding: 7

    readonly property bool lightTheme: palette.window.hslLightness > 0.5

    color: enabled ? palette.text : Qt.alpha(palette.text, 0.4)
    selectionColor: palette.highlight
    selectedTextColor: palette.highlightedText
    placeholderTextColor: palette.placeholderText

    PlaceholderText {
        id: placeholder
        x: control.leftPadding
        y: control.topPadding
        width: control.width - (control.leftPadding + control.rightPadding)
        height: control.height - (control.topPadding + control.bottomPadding)
        text: control.placeholderText
        font: control.font
        color: control.placeholderTextColor
        verticalAlignment: control.verticalAlignment
        visible: !control.length && !control.preeditText && (!control.activeFocus || control.horizontalAlignment !== Qt.AlignHCenter)
        elide: Text.ElideRight
        renderType: control.renderType
    }

    background: Rectangle {
        implicitWidth: 200
        implicitHeight: 64
        radius: 4
        color: control.activeFocus ? (control.lightTheme ? "#ffffff" : Qt.darker(control.palette.base, 1.12))
             : control.enabled ? control.palette.base : Qt.alpha(control.palette.base, 0.5)
        border.color: control.palette.midlight
        Rectangle {
            x: 2
            width: parent.width - 4
            height: control.activeFocus ? 2 : 1
            anchors.bottom: parent.bottom
            color: control.activeFocus ? control.palette.accent : control.enabled ? control.palette.mid : "transparent"
        }
    }
}
