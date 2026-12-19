// A Windows 11 text box: a light border with a darker line along the bottom
// that turns into a thicker accent line while typing.
import QtQuick
import QtQuick.Controls.impl
import QtQuick.Templates as T

T.TextField {
    id: control

    implicitWidth: implicitBackgroundWidth + leftInset + rightInset
                   || Math.max(contentWidth, placeholder.implicitWidth) + leftPadding + rightPadding
    implicitHeight: Math.max(implicitBackgroundHeight + topInset + bottomInset,
                             contentHeight + topPadding + bottomPadding,
                             placeholder.implicitHeight + topPadding + bottomPadding)

    leftPadding: 11
    rightPadding: 11
    topPadding: 5
    bottomPadding: 6

    readonly property bool lightTheme: palette.window.hslLightness > 0.5

    color: enabled ? palette.text : Qt.alpha(palette.text, 0.4)
    selectionColor: palette.highlight
    selectedTextColor: palette.highlightedText
    placeholderTextColor: palette.placeholderText
    verticalAlignment: TextInput.AlignVCenter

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
        implicitWidth: 160
        implicitHeight: 32
        radius: 4
        color: control.activeFocus ? (control.lightTheme ? "#ffffff" : Qt.darker(control.palette.base, 1.12))
             : control.hovered && control.enabled ? Qt.tint(control.palette.base, control.lightTheme ? "#06000000" : "#08ffffff")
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
