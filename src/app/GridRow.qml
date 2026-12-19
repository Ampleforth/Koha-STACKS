// A row of a grid, or its header.
import QtQuick

Rectangle {
    property bool heading: false
    property bool alternate: false
    color: heading ? backend.colors.header
         : alternate ? Qt.tint(backend.colors.surface, Qt.alpha(backend.colors.text, 0.025)) : backend.colors.surface
    border.color: backend.colors.grid
}
