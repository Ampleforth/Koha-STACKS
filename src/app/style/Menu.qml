// A Windows 11 menu: a rounded panel of rows.
import QtQuick
import QtQuick.Controls.impl
import QtQuick.Templates as T
import QtQuick.Window

T.Menu {
    id: control

    implicitWidth: Math.max(implicitBackgroundWidth + leftInset + rightInset,
                            contentWidth + leftPadding + rightPadding)
    implicitHeight: Math.max(implicitBackgroundHeight + topInset + bottomInset,
                             contentHeight + topPadding + bottomPadding)

    margins: 0
    padding: 4
    overlap: 1

    readonly property bool lightTheme: palette.window.hslLightness > 0.5

    delegate: MenuItem {}

    contentItem: ListView {
        implicitHeight: contentHeight
        model: control.contentModel
        interactive: Window.window ? contentHeight + control.topPadding + control.bottomPadding > control.height : false
        clip: true
        currentIndex: control.currentIndex
        T.ScrollBar.vertical: ScrollBar {}
    }

    background: Rectangle {
        implicitWidth: 180
        implicitHeight: 36
        radius: 8
        color: control.lightTheme ? Qt.tint(control.palette.base, "#08f3f3f3") : Qt.lighter(control.palette.base, 1.06)
        border.color: control.palette.midlight
    }

    T.Overlay.modal: Rectangle { color: "transparent" }
    T.Overlay.modeless: Rectangle { color: "transparent" }
}
