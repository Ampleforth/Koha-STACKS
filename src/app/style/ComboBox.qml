// A Windows 11 drop-down: a button with a chevron, opening a rounded list
// that marks the current choice with an accent bar.
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.impl
import QtQuick.Templates as T

T.ComboBox {
    id: control

    implicitWidth: Math.max(implicitBackgroundWidth + leftInset + rightInset,
                            implicitContentWidth + leftPadding + rightPadding)
    implicitHeight: Math.max(implicitBackgroundHeight + topInset + bottomInset,
                             implicitContentHeight + topPadding + bottomPadding,
                             implicitIndicatorHeight + topPadding + bottomPadding)

    leftPadding: 11
    rightPadding: 11 + (indicator ? indicator.width + 8 : 0)
    topPadding: 5
    bottomPadding: 6

    readonly property bool lightTheme: palette.window.hslLightness > 0.5

    delegate: T.ItemDelegate {
        id: choice
        required property var model
        required property int index
        width: ListView.view.width
        implicitHeight: 34
        leftPadding: 14
        rightPadding: 12
        text: model[control.textRole] === undefined ? modelData : model[control.textRole]
        readonly property var modelData: model.modelData
        highlighted: control.highlightedIndex === index
        hoverEnabled: control.hoverEnabled
        contentItem: Text {
            text: choice.text
            font: control.font
            color: control.palette.text
            elide: Text.ElideRight
            verticalAlignment: Text.AlignVCenter
        }
        background: Rectangle {
            x: 4
            width: parent.width - 8
            radius: 4
            color: choice.down ? Qt.alpha(control.palette.text, 0.05)
                 : choice.highlighted || choice.hovered || control.currentIndex === choice.index ? Qt.alpha(control.palette.text, 0.07)
                 : "transparent"
            Rectangle {
                visible: control.currentIndex === choice.index
                width: 3
                height: 16
                radius: 1.5
                anchors.verticalCenter: parent.verticalCenter
                color: control.palette.accent
            }
        }
    }

    indicator: ColorImage {
        x: control.mirrored ? 11 : control.width - width - 11
        y: (control.height - height) / 2
        width: 12
        height: 12
        sourceSize: Qt.size(24, 24)
        source: "images/chevron-down.svg"
        color: control.enabled ? control.palette.placeholderText : Qt.alpha(control.palette.placeholderText, 0.5)
    }

    contentItem: T.TextField {
        leftPadding: 0
        rightPadding: 0
        topPadding: 0
        bottomPadding: 0
        text: control.editable ? control.editText : control.displayText
        enabled: control.editable
        autoScroll: control.editable
        readOnly: control.down
        inputMethodHints: control.inputMethodHints
        validator: control.validator
        selectByMouse: control.selectTextByMouse
        font: control.font
        color: !control.enabled ? Qt.alpha(control.palette.buttonText, 0.4)
             : control.editable ? control.palette.text : control.palette.buttonText
        selectionColor: control.palette.highlight
        selectedTextColor: control.palette.highlightedText
        verticalAlignment: Text.AlignVCenter
    }

    background: Rectangle {
        implicitWidth: 140
        implicitHeight: 32
        radius: 4
        color: control.editable && control.activeFocus ? (control.lightTheme ? "#ffffff" : Qt.darker(control.palette.base, 1.12))
             : control.down ? Qt.tint(control.palette.button, control.lightTheme ? "#05000000" : "#05ffffff")
             : control.hovered && control.enabled ? Qt.tint(control.palette.button, control.lightTheme ? "#0a000000" : "#0fffffff")
             : control.palette.button
        border.color: control.palette.midlight
        Rectangle {
            visible: control.enabled
            x: control.editable ? 2 : parent.radius
            width: parent.width - 2 * x
            height: control.editable && control.activeFocus ? 2 : 1
            anchors.bottom: parent.bottom
            color: control.editable && control.activeFocus ? control.palette.accent
                 : control.editable ? control.palette.mid
                 : Qt.tint(control.palette.midlight, Qt.alpha(control.palette.mid, 0.45))
        }
        Rectangle {
            visible: control.visualFocus && !control.editable
            anchors.fill: parent
            anchors.margins: -3
            radius: parent.radius + 3
            color: "transparent"
            border.width: 2
            border.color: control.palette.windowText
        }
    }

    popup: T.Popup {
        y: control.height + 2
        width: Math.max(control.width, contentItem.implicitWidth)
        height: Math.min(contentItem.implicitHeight + topPadding + bottomPadding, control.Window.height - topMargin - bottomMargin)
        topMargin: 8
        bottomMargin: 8
        padding: 4
        font: control.font
        palette: control.palette

        contentItem: ListView {
            clip: true
            implicitHeight: contentHeight
            model: control.delegateModel
            currentIndex: control.highlightedIndex
            highlightMoveDuration: 0
            T.ScrollBar.vertical: ScrollBar {}
        }

        background: Rectangle {
            radius: 8
            color: control.lightTheme ? Qt.tint(control.palette.base, "#08f3f3f3") : Qt.lighter(control.palette.base, 1.06)
            border.color: control.palette.midlight
            Rectangle {
                z: -1
                anchors.fill: parent
                anchors.margins: -1
                anchors.topMargin: 1
                anchors.bottomMargin: -4
                radius: 9
                color: Qt.rgba(0, 0, 0, control.lightTheme ? 0.07 : 0.3)
            }
        }
    }
}
