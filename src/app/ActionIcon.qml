// A small icon button with a tooltip.
import QtQuick
import QtQuick.Controls

ToolButton {
    property string hint
    icon.width: 18
    icon.height: 18
    icon.color: backend.colors.text
    implicitWidth: 36
    implicitHeight: 36
    ToolTip.visible: hovered && hint.length > 0
    ToolTip.text: hint
}
