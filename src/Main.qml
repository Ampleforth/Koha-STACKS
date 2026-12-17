import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs

ApplicationWindow {
    id: win
    width: 1120
    height: 760
    minimumWidth: 900
    minimumHeight: 640
    visible: true
    title: qsTr("Retagger")
    readonly property var colors: backend.themes.find(entry => entry.id === backend.themeId) || backend.themes[0]
    readonly property color backgroundColor: colors.background
    readonly property color surfaceColor: colors.surface
    readonly property color alternateColor: colors.background
    readonly property color tableHeaderColor: colors.header
    readonly property color activeColor: Qt.tint(colors.header, Qt.alpha(colors.accent, colors.light ? 0.12 : 0.16))
    readonly property color gridColor: colors.grid
    readonly property color foregroundColor: colors.text
    readonly property color secondaryColor: colors.secondary
    readonly property color selectionColor: colors.accent
    readonly property color dangerColor: colors.remove
    readonly property color successColor: colors.fields[2]
    readonly property color warningColor: colors.fields[4]
    readonly property color infoColor: colors.copy
    color: backgroundColor
    palette.window: backgroundColor
    palette.windowText: foregroundColor
    palette.base: surfaceColor
    palette.alternateBase: alternateColor
    palette.button: tableHeaderColor
    palette.buttonText: foregroundColor
    palette.text: foregroundColor
    palette.placeholderText: secondaryColor
    palette.highlight: selectionColor
    palette.highlightedText: colors.highlightText
    palette.mid: colors.outline
    palette.toolTipBase: tableHeaderColor
    palette.toolTipText: foregroundColor
    Overlay.modal: Rectangle { color: "#a014151c" }

    readonly property var last: backend.lastResult
    readonly property bool hasResult: last.outcome !== undefined
    readonly property bool tagPresent: backend.fieldCount > 0

    function outcomeColor(outcome) {
        switch (outcome) {
        case "converted": return successColor
        case "readonly": return infoColor
        case "already": return selectionColor
        case "skipped": return warningColor
        default: return dangerColor
        }
    }

    function outcomeLabel(outcome) {
        switch (outcome) {
        case "converted": return qsTr("Converted")
        case "readonly": return qsTr("Read only")
        case "already": return qsTr("Already ISO")
        case "skipped": return qsTr("Skipped")
        default: return qsTr("Failed")
        }
    }

    function formatColor(key) {
        switch (key) {
        case "itg16": return colors.fields[1]
        case "techlogic": return colors.edit
        case "iso": return selectionColor
        case "interrupted": return warningColor
        default: return secondaryColor
        }
    }

    function readerHeadline() {
        switch (backend.readerState) {
        case "ready": return backend.simulator ? qsTr("Simulated reader connected") : qsTr("Reader connected")
        case "searching": return qsTr("Looking for the reader…")
        case "offline": return qsTr("Reader not connected")
        case "trouble": return qsTr("Reader problem")
        default: return qsTr("Reading paused")
        }
    }

    function readerColor() {
        switch (backend.readerState) {
        case "ready": return successColor
        case "searching": return warningColor
        case "offline": return dangerColor
        case "trouble": return warningColor
        default: return secondaryColor
        }
    }

    function cardHeadline() {
        if (backend.phase === "reading")
            return qsTr("Reading tag…")
        if (backend.phase === "writing")
            return qsTr("Writing ISO data…")
        if (backend.readerState === "trouble")
            return qsTr("The reader can't look for tags")
        if (backend.readerState !== "ready")
            return backend.running ? qsTr("Waiting for the reader") : qsTr("Reading is paused")
        if (hasResult && tagPresent) {
            switch (last.outcome) {
            case "converted": return qsTr("Converted to ISO")
            case "readonly": return qsTr("Read (no changes made)")
            case "already": return qsTr("Already ISO 28560-2")
            case "skipped": return qsTr("Not converted")
            default: return qsTr("Conversion failed")
            }
        }
        return hasResult ? qsTr("Ready for the next item") : qsTr("Place an item on the reader")
    }

    function timeOf(iso) {
        const date = new Date(iso)
        return isNaN(date) ? "" : date.toLocaleTimeString(Qt.locale(), Locale.ShortFormat)
    }

    function simulate(kind) {
        if (backend.simulator)
            backend.simulate(kind)
    }

    onClosing: function(event) {
        if (backend.phase === "writing") {
            event.accepted = false
            quitDialog.open()
        }
    }

    Shortcut { sequence: "F1"; onActivated: helpDialog.open() }
    Shortcut { sequence: "Ctrl+Q"; onActivated: win.close() }
    Shortcut { sequence: "Ctrl+R"; onActivated: backend.running ? backend.stop() : backend.start() }
    Shortcut { sequence: "Ctrl+,"; onActivated: settingsEditor.edit(0) }
    Shortcut { sequence: "Ctrl+PgDown"; enabled: settingsEditor.opened; onActivated: settingsTabs.currentIndex = (settingsTabs.currentIndex + 1) % settingsTabs.count }
    Shortcut { sequence: "Ctrl+PgUp"; enabled: settingsEditor.opened; onActivated: settingsTabs.currentIndex = (settingsTabs.currentIndex + settingsTabs.count - 1) % settingsTabs.count }
    Shortcut { sequence: "Ctrl+1"; enabled: backend.simulator; onActivated: win.simulate("itg16") }
    Shortcut { sequence: "Ctrl+2"; enabled: backend.simulator; onActivated: win.simulate("techlogic") }
    Shortcut { sequence: "Ctrl+3"; enabled: backend.simulator; onActivated: win.simulate("iso") }
    Shortcut { sequence: "Ctrl+4"; enabled: backend.simulator; onActivated: win.simulate("blank") }
    Shortcut { sequence: "Ctrl+5"; enabled: backend.simulator; onActivated: win.simulate("locked") }
    Shortcut { sequence: "Ctrl+6"; enabled: backend.simulator; onActivated: win.simulate("unknown") }
    Shortcut { sequence: "Ctrl+0"; enabled: backend.simulator; onActivated: win.simulate("clear") }

    component Caption: Label {
        color: win.secondaryColor
        wrapMode: Text.Wrap
    }

    component Heading: Label {
        font.pixelSize: 22
        font.bold: true
    }

    component Panel: Rectangle {
        color: win.surfaceColor
        border.color: win.gridColor
        radius: 4
    }

    component ActionIcon: ToolButton {
        id: action
        property string hint
        icon.width: 20
        icon.height: 20
        implicitWidth: 40
        implicitHeight: 36
        ToolTip.visible: hovered
        ToolTip.text: hint
        background: Rectangle {
            anchors.centerIn: parent
            width: Math.min(parent.width, 38)
            height: Math.min(parent.height, 38)
            radius: 3
            color: action.down ? win.gridColor : action.hovered ? win.activeColor : "transparent"
            border.color: action.activeFocus ? action.icon.color : "transparent"
        }
    }

    component GridDivider: Rectangle {
        Layout.preferredWidth: 1
        Layout.fillHeight: true
        color: win.gridColor
    }

    component GridRow: Rectangle {
        property bool heading: false
        property bool alternate: false
        color: heading ? win.tableHeaderColor : alternate ? win.alternateColor : win.surfaceColor
        border.color: win.gridColor
    }

    component NavigationButton: Button {
        id: tab
        property bool outlineOnly: false
        implicitHeight: 34
        leftPadding: 15
        rightPadding: 15
        contentItem: Label {
            text: tab.text
            color: tab.checked ? win.selectionColor : win.secondaryColor
            font.bold: tab.checked
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
        background: Rectangle {
            radius: 3
            color: tab.outlineOnly && tab.checked ? "transparent"
                   : tab.checked ? win.activeColor : tab.hovered ? win.alternateColor : "transparent"
            border.color: tab.activeFocus || (tab.outlineOnly && tab.checked) ? win.selectionColor
                          : tab.checked ? win.gridColor : "transparent"
        }
    }

    component PrimaryButton: Button {
        id: primary
        leftPadding: 12
        rightPadding: 12
        highlighted: true
        contentItem: Label {
            text: primary.text
            color: primary.enabled ? win.foregroundColor : win.secondaryColor
            font.bold: true
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
        background: Rectangle {
            implicitHeight: 34
            radius: 3
            color: !primary.enabled ? win.alternateColor
                : primary.down ? win.gridColor : primary.hovered ? win.activeColor : win.tableHeaderColor
            border.color: primary.enabled ? win.selectionColor : win.gridColor
            border.width: primary.activeFocus ? 2 : 1
        }
    }

    component FieldOutline: Rectangle {
        property bool focused: false
        anchors.fill: parent
        radius: 2
        color: "transparent"
        border.width: focused ? 2 : 1
        border.color: focused ? win.selectionColor : win.colors.outline
    }

    component OutlinedTextField: TextField {
        id: field
        FieldOutline { focused: field.activeFocus }
    }

    component OutlinedComboBox: ComboBox {
        id: field
        FieldOutline { focused: field.activeFocus }
    }

    component OutlinedSpinBox: SpinBox {
        id: field
        FieldOutline { focused: field.activeFocus }
    }

    component OutlinedCheckBox: CheckBox {
        id: field
        FieldOutline {
            parent: field.indicator
            focused: field.activeFocus
        }
    }

    component Chip: Rectangle {
        property alias text: chipLabel.text
        property color tint: win.selectionColor
        implicitWidth: chipLabel.implicitWidth + 16
        implicitHeight: chipLabel.implicitHeight + 6
        radius: 3
        color: Qt.alpha(tint, win.colors.light ? 0.12 : 0.16)
        border.color: Qt.alpha(tint, 0.55)
        Label {
            id: chipLabel
            anchors.centerIn: parent
            color: parent.tint
            font.bold: true
        }
    }

    component SettingsGroup: Rectangle {
        id: group
        default property alias content: groupContent.data
        property string title
        Layout.fillWidth: true
        implicitHeight: groupContent.implicitHeight + 24
        color: "transparent"
        radius: 4
        border.color: win.colors.outline
        ColumnLayout {
            id: groupContent
            anchors.fill: parent
            anchors.margins: 12
            spacing: 6
            Label { text: group.title; font.bold: true; visible: text.length > 0 }
        }
    }

    component SimulateButton: Button {
        property string kind
        Layout.fillWidth: true
        onClicked: win.simulate(kind)
    }

    component EditorDialog: Dialog {
        anchors.centerIn: Overlay.overlay
        modal: true
        closePolicy: Popup.NoAutoClose
        background: Panel {}
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 26
        spacing: 14

        Panel {
            Layout.fillWidth: true
            Layout.preferredHeight: 56
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 14
                anchors.rightMargin: 12
                spacing: 7
                Image {
                    Layout.preferredWidth: 32
                    Layout.preferredHeight: 32
                    sourceSize: Qt.size(64, 64)
                    source: "qrc:/retagger.png"
                    fillMode: Image.PreserveAspectFit
                }
                Label { text: qsTr("Retagger"); font.pixelSize: 24; font.bold: true }
                Item { Layout.fillWidth: true }
                Chip {
                    objectName: "modeChip"
                    tint: backend.writeTags ? win.successColor : win.infoColor
                    text: backend.writeTags ? qsTr("Writing ISO tags") : qsTr("Read only")
                }
                Chip {
                    visible: backend.simulator
                    tint: win.warningColor
                    text: qsTr("Simulated reader")
                }
                Item { Layout.preferredWidth: 6 }
                ActionIcon {
                    objectName: "openSettings"
                    icon.source: "qrc:/gear.svg"
                    icon.color: win.selectionColor
                    Accessible.name: qsTr("Settings")
                    hint: qsTr("Settings")
                    onClicked: settingsEditor.edit(0)
                }
                ActionIcon {
                    objectName: "openHelp"
                    icon.source: "qrc:/help.svg"
                    icon.color: win.selectionColor
                    Accessible.name: qsTr("Help")
                    hint: qsTr("Help")
                    onClicked: helpDialog.open()
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 18

            Panel {
                Layout.preferredWidth: 360
                Layout.fillHeight: true
                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 20
                    spacing: 10

                    Heading { text: qsTr("Reader") }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        Rectangle {
                            Layout.preferredWidth: 10
                            Layout.preferredHeight: 10
                            radius: 5
                            color: win.readerColor()
                        }
                        Label {
                            objectName: "readerHeadline"
                            Layout.fillWidth: true
                            text: win.readerHeadline()
                            font.bold: true
                            elide: Text.ElideRight
                        }
                    }
                    Caption {
                        objectName: "readerText"
                        Layout.fillWidth: true
                        text: backend.readerText
                        visible: text.length > 0
                        maximumLineCount: 3
                        elide: Text.ElideRight
                    }

                    Rectangle {
                        id: statusCard
                        objectName: "statusCard"
                        Layout.fillWidth: true
                        Layout.topMargin: 6
                        implicitHeight: card.implicitHeight + 32
                        radius: 4
                        readonly property bool showResult: win.hasResult && backend.phase === "idle"
                        readonly property color tint: showResult && win.tagPresent ? win.outcomeColor(win.last.outcome) : win.gridColor
                        color: showResult && win.tagPresent ? Qt.alpha(tint, win.colors.light ? 0.08 : 0.1) : win.tableHeaderColor
                        border.color: tint
                        border.width: showResult && win.tagPresent ? 2 : 1
                        ColumnLayout {
                            id: card
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.top: parent.top
                            anchors.margins: 16
                            spacing: 6
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                BusyIndicator {
                                    visible: backend.phase !== "idle"
                                    running: visible
                                    Layout.preferredWidth: 28
                                    Layout.preferredHeight: 28
                                }
                                Label {
                                    objectName: "cardHeadline"
                                    Layout.fillWidth: true
                                    text: win.cardHeadline()
                                    font.pixelSize: 19
                                    font.bold: true
                                    wrapMode: Text.Wrap
                                    color: statusCard.showResult && win.tagPresent ? statusCard.tint : win.foregroundColor
                                }
                            }
                            Caption {
                                Layout.fillWidth: true
                                visible: !win.hasResult
                                text: backend.writeTags
                                    ? qsTr("ITG 16 and Tech Logic tags are rewritten as ISO 28560-2. A chime plays when the tag is done.")
                                    : qsTr("Read-only mode: tags are read and checked, but nothing is written.")
                            }
                            Caption {
                                Layout.fillWidth: true
                                visible: win.hasResult && !win.tagPresent && backend.phase === "idle"
                                text: qsTr("Last item")
                            }
                            Label {
                                objectName: "cardItemId"
                                Layout.fillWidth: true
                                visible: win.hasResult
                                text: win.last.itemId || qsTr("No item ID")
                                font.pixelSize: 26
                                font.bold: true
                                font.family: "monospace"
                                elide: Text.ElideRight
                            }
                            Flow {
                                Layout.fillWidth: true
                                visible: win.hasResult
                                spacing: 6
                                Chip {
                                    text: win.last.fromName || ""
                                    tint: win.formatColor(win.last.from)
                                }
                                Label {
                                    visible: win.last.outcome === "converted"
                                    text: "→"
                                    color: win.secondaryColor
                                    topPadding: 2
                                }
                                Chip {
                                    visible: win.last.outcome === "converted"
                                    text: qsTr("ISO 28560-2")
                                    tint: win.selectionColor
                                }
                                Chip {
                                    visible: win.last.outcome !== "converted"
                                    text: win.outcomeLabel(win.last.outcome)
                                    tint: win.outcomeColor(win.last.outcome)
                                }
                            }
                            Label {
                                objectName: "cardMessage"
                                Layout.fillWidth: true
                                visible: win.hasResult
                                text: win.last.message || ""
                                wrapMode: Text.Wrap
                            }
                            Caption {
                                Layout.fillWidth: true
                                visible: win.hasResult
                                text: qsTr("UID %1").arg(win.last.uid || "")
                                font.family: "monospace"
                            }
                        }
                    }

                    Item { Layout.fillHeight: true }

                    RowLayout {
                        Layout.fillWidth: true
                        OutlinedCheckBox {
                            objectName: "writeTags"
                            Layout.fillWidth: true
                            text: qsTr("Write ISO data to tags")
                            checked: backend.writeTags
                            onToggled: backend.setWriteTags(checked)
                            ToolTip.visible: hovered
                            ToolTip.delay: 600
                            ToolTip.text: qsTr("Turn this off to read tags and see what would be written without changing them.")
                        }
                        Button {
                            objectName: "toggleReading"
                            text: backend.running ? qsTr("Pause reading") : qsTr("Resume reading")
                            onClicked: backend.running ? backend.stop() : backend.start()
                        }
                    }

                    Rectangle {
                        objectName: "simulatorPanel"
                        visible: backend.simulator
                        Layout.fillWidth: true
                        Layout.topMargin: 6
                        implicitHeight: simulatorContent.implicitHeight + 24
                        radius: 4
                        color: "transparent"
                        border.color: Qt.alpha(win.warningColor, 0.6)
                        ColumnLayout {
                            id: simulatorContent
                            anchors.fill: parent
                            anchors.margins: 12
                            spacing: 6
                            Label { text: qsTr("Simulated reader"); font.bold: true; color: win.warningColor }
                            Caption {
                                Layout.fillWidth: true
                                text: qsTr("Place a fictional tag on the reader (Ctrl+1 to Ctrl+6):")
                            }
                            GridLayout {
                                Layout.fillWidth: true
                                columns: 3
                                columnSpacing: 6
                                rowSpacing: 6
                                SimulateButton { kind: "itg16"; text: qsTr("ITG 16") }
                                SimulateButton { kind: "techlogic"; text: qsTr("Tech Logic") }
                                SimulateButton { kind: "iso"; text: qsTr("ISO") }
                                SimulateButton { kind: "blank"; text: qsTr("Blank tag") }
                                SimulateButton { kind: "locked"; text: qsTr("Locked tag") }
                                SimulateButton { kind: "unknown"; text: qsTr("Other data") }
                            }
                            Button {
                                objectName: "removeSimulatedTags"
                                Layout.fillWidth: true
                                text: qsTr("Take the tags off the reader (Ctrl+0)")
                                enabled: win.tagPresent
                                onClicked: win.simulate("clear")
                            }
                        }
                    }
                }
            }

            Panel {
                Layout.fillWidth: true
                Layout.fillHeight: true
                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 20
                    spacing: 10

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        Heading { text: qsTr("Session") }
                        Item { Layout.fillWidth: true }
                        Repeater {
                            model: [
                                {key: "converted", label: qsTr("Converted")},
                                {key: "already", label: qsTr("Already ISO")},
                                {key: "readonly", label: qsTr("Read only")},
                                {key: "skipped", label: qsTr("Skipped")},
                                {key: "failed", label: qsTr("Failed")}
                            ]
                            delegate: Chip {
                                required property var modelData
                                objectName: "count-" + modelData.key
                                visible: modelData.key !== "readonly" || backend.counts.readonly > 0
                                tint: win.outcomeColor(modelData.key)
                                text: modelData.label + "  " + (backend.counts[modelData.key] || 0)
                            }
                        }
                    }
                    Caption {
                        Layout.fillWidth: true
                        text: qsTr("Every result is also saved to retag-log.csv in the log folder.")
                        ToolTip.visible: logHover.hovered
                        ToolTip.text: backend.logFile
                        HoverHandler { id: logHover }
                    }

                    ListView {
                        id: resultList
                        objectName: "resultList"
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        model: backend.results
                        readonly property real formatWidth: 130
                        readonly property real resultWidth: Math.max(220, (width - 12) * 0.46)
                        ScrollBar.vertical: ScrollBar {}
                        headerPositioning: ListView.OverlayHeader
                        header: GridRow {
                            z: 2
                            heading: true
                            width: resultList.width - 12
                            implicitHeight: 36
                            visible: resultList.count > 0
                            height: visible ? implicitHeight : 0
                            RowLayout {
                                anchors.fill: parent
                                spacing: 0
                                Label {
                                    Layout.fillWidth: true
                                    Layout.preferredWidth: 1
                                    Layout.leftMargin: 12
                                    text: qsTr("Item")
                                    color: win.secondaryColor
                                    font.bold: true
                                }
                                GridDivider {}
                                Label {
                                    Layout.preferredWidth: resultList.formatWidth - 24
                                    Layout.minimumWidth: resultList.formatWidth - 24
                                    Layout.maximumWidth: resultList.formatWidth - 24
                                    Layout.leftMargin: 12
                                    Layout.rightMargin: 12
                                    text: qsTr("Was")
                                    color: win.secondaryColor
                                    font.bold: true
                                }
                                GridDivider {}
                                Label {
                                    Layout.preferredWidth: resultList.resultWidth - 24
                                    Layout.minimumWidth: resultList.resultWidth - 24
                                    Layout.maximumWidth: resultList.resultWidth - 24
                                    Layout.leftMargin: 12
                                    Layout.rightMargin: 12
                                    text: qsTr("Result")
                                    color: win.secondaryColor
                                    font.bold: true
                                }
                            }
                        }
                        delegate: GridRow {
                            id: row
                            required property var modelData
                            required property int index
                            alternate: index % 2 !== 0
                            width: ListView.view.width - 12
                            height: Math.max(56, Math.max(itemColumn.implicitHeight, resultColumn.implicitHeight) + 16)
                            RowLayout {
                                anchors.fill: parent
                                spacing: 0
                                ColumnLayout {
                                    id: itemColumn
                                    Layout.fillWidth: true
                                    Layout.preferredWidth: 1
                                    Layout.leftMargin: 12
                                    Layout.rightMargin: 12
                                    spacing: 2
                                    Label {
                                        Layout.fillWidth: true
                                        text: row.modelData.itemId || qsTr("No item ID")
                                        font.bold: true
                                        font.family: "monospace"
                                        elide: Text.ElideRight
                                    }
                                    Caption {
                                        Layout.fillWidth: true
                                        text: qsTr("%1 · UID %2").arg(win.timeOf(row.modelData.time)).arg(row.modelData.uid)
                                        elide: Text.ElideRight
                                        wrapMode: Text.NoWrap
                                    }
                                }
                                GridDivider {}
                                Label {
                                    Layout.preferredWidth: resultList.formatWidth - 24
                                    Layout.minimumWidth: resultList.formatWidth - 24
                                    Layout.maximumWidth: resultList.formatWidth - 24
                                    Layout.leftMargin: 12
                                    Layout.rightMargin: 12
                                    text: row.modelData.fromName
                                    color: win.formatColor(row.modelData.from)
                                    elide: Text.ElideRight
                                }
                                GridDivider {}
                                ColumnLayout {
                                    id: resultColumn
                                    Layout.preferredWidth: resultList.resultWidth - 24
                                    Layout.minimumWidth: resultList.resultWidth - 24
                                    Layout.maximumWidth: resultList.resultWidth - 24
                                    Layout.leftMargin: 12
                                    Layout.rightMargin: 12
                                    spacing: 2
                                    Label {
                                        text: win.outcomeLabel(row.modelData.outcome)
                                        color: win.outcomeColor(row.modelData.outcome)
                                        font.bold: true
                                    }
                                    Caption {
                                        Layout.fillWidth: true
                                        text: row.modelData.message
                                        maximumLineCount: 3
                                        elide: Text.ElideRight
                                    }
                                }
                            }
                        }
                        Caption {
                            anchors.centerIn: parent
                            width: Math.min(parent.width - 40, 360)
                            horizontalAlignment: Text.AlignHCenter
                            visible: resultList.count === 0
                            text: qsTr("Each tag you place on the reader is listed here with what it was and what Retagger did.")
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        Button {
                            objectName: "saveResults"
                            text: qsTr("Save results…")
                            enabled: resultList.count > 0
                            onClicked: saveResultsDialog.open()
                        }
                        Button {
                            text: qsTr("Clear")
                            enabled: resultList.count > 0
                            onClicked: clearDialog.open()
                        }
                        Caption {
                            Layout.fillWidth: true
                            text: backend.status
                            elide: Text.ElideRight
                            wrapMode: Text.NoWrap
                        }
                        Button {
                            text: qsTr("Open log folder")
                            onClicked: backend.openDataFolder()
                        }
                    }
                }
            }
        }
    }

    FileDialog {
        id: saveResultsDialog
        title: qsTr("Save results")
        fileMode: FileDialog.SaveFile
        defaultSuffix: "csv"
        nameFilters: [qsTr("CSV files (*.csv)")]
        onAccepted: backend.exportResults(selectedFile)
    }

    FileDialog {
        id: soundDialog
        property string key
        title: qsTr("Choose a WAV sound")
        fileMode: FileDialog.OpenFile
        nameFilters: [qsTr("WAV sounds (*.wav)")]
        onAccepted: soundEditor[key] = backend.urlToPath(selectedFile)
    }

    EditorDialog {
        id: settingsEditor
        objectName: "settingsEditor"
        title: qsTr("Settings")
        width: Math.min(win.width - 36, 780)
        height: Math.min(win.height - 36, 640)
        function edit(page) {
            readerEditor.load()
            formatsEditor.load()
            isoEditor.load()
            soundEditor.load()
            settingsTabs.currentIndex = page
            open()
        }
        contentItem: RowLayout {
            spacing: 14
            ListView {
                id: settingsTabs
                objectName: "settingsTabs"
                Layout.preferredWidth: 150
                Layout.preferredHeight: contentHeight
                Layout.alignment: Qt.AlignTop
                model: [qsTr("Reader"), qsTr("Tag formats"), qsTr("ISO output"), qsTr("Sound"), qsTr("Appearance"), qsTr("About")]
                delegate: NavigationButton {
                    required property int index
                    required property string modelData
                    width: ListView.view.width
                    text: modelData
                    checked: settingsTabs.currentIndex === index
                    onClicked: settingsTabs.currentIndex = index
                }
            }
            GridDivider {}
            StackLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                currentIndex: settingsTabs.currentIndex

                ScrollView {
                    contentWidth: availableWidth
                    clip: true
                    ColumnLayout {
                        id: readerEditor
                        width: parent.width
                        spacing: 10
                        function load() {
                            const s = backend.settings
                            readerType.currentIndex = Math.max(0, readerType.indexOfValue(s.reader))
                            networkHost.text = s.networkHost
                            networkPort.value = s.networkPort
                            busAddress.text = s.busAddress
                            pollInterval.value = s.pollInterval
                            byteOrder.currentIndex = s.reverseBlockBytes ? 0 : 1
                            autoStart.checked = s.autoStart
                            logCommunication.checked = s.logCommunication
                        }
                        function save() {
                            backend.saveSettings({reader: readerType.currentValue, networkHost: networkHost.text,
                                                  networkPort: networkPort.value, busAddress: busAddress.text,
                                                  pollInterval: pollInterval.value, reverseBlockBytes: byteOrder.currentIndex === 0,
                                                  autoStart: autoStart.checked, logCommunication: logCommunication.checked})
                        }
                        Caption {
                            Layout.fillWidth: true
                            text: readerType.currentValue === "tcp"
                                ? qsTr("Network readers such as the ID ISC.PRH200 wand must be in ISO Host Mode and reachable from this PC. FEIG's Reader Discovery Tool or ISOStart shows a reader's address. Only one program can be connected to it at a time.")
                                : qsTr("Retagger works with FEIG HF USB readers such as the ID MR103 and ID ISC.MR102, through FEIG's feusb.dll.")
                        }
                        GridLayout {
                            columns: 2
                            columnSpacing: 12
                            rowSpacing: 8
                            Layout.fillWidth: true
                            Label { text: qsTr("Reader") }
                            OutlinedComboBox {
                                id: readerType
                                objectName: "readerType"
                                Layout.fillWidth: true
                                textRole: "text"
                                valueRole: "value"
                                model: [{text: qsTr("FEIG USB reader"), value: "feusb"},
                                        {text: qsTr("FEIG network reader (PRH200 wand, Wi-Fi or LAN)"), value: "tcp"},
                                        {text: qsTr("Simulated reader (no hardware)"), value: "simulator"}]
                            }
                            Label { text: qsTr("IP address"); visible: readerType.currentValue === "tcp" }
                            OutlinedTextField {
                                id: networkHost
                                objectName: "networkHost"
                                visible: readerType.currentValue === "tcp"
                                Layout.fillWidth: true
                                placeholderText: qsTr("The wand's IP address or host name")
                                Accessible.name: qsTr("Network reader IP address")
                            }
                            Label { text: qsTr("Port"); visible: readerType.currentValue === "tcp" }
                            RowLayout {
                                visible: readerType.currentValue === "tcp"
                                OutlinedSpinBox {
                                    id: networkPort
                                    from: 1
                                    to: 65535
                                    editable: true
                                    textFromValue: function(value) { return String(value) }
                                    valueFromText: function(text) { return parseInt(text) || 10001 }
                                }
                                Caption { Layout.fillWidth: true; text: qsTr("FEIG readers usually use 10001.") }
                            }
                            Label { text: qsTr("feusb.dll"); visible: readerType.currentValue === "feusb" }
                            Label {
                                visible: readerType.currentValue === "feusb"
                                objectName: "libraryLocation"
                                Layout.fillWidth: true
                                wrapMode: backend.libraryLocation ? Text.WrapAnywhere : Text.Wrap
                                text: backend.libraryLocation || qsTr("Not found. Copy the 64-bit feusb.dll from FEIG's USB driver package next to Retagger.exe.")
                                color: backend.libraryLocation ? win.secondaryColor : win.warningColor
                            }
                            Label { text: qsTr("Bus address") }
                            RowLayout {
                                OutlinedTextField {
                                    id: busAddress
                                    Layout.preferredWidth: 70
                                    maximumLength: 4
                                    Accessible.name: qsTr("Bus address")
                                }
                                Caption { Layout.fillWidth: true; text: qsTr("Hexadecimal. FF reaches a single reader at any address.") }
                            }
                            Label { text: qsTr("Poll interval") }
                            RowLayout {
                                OutlinedSpinBox {
                                    id: pollInterval
                                    from: 100
                                    to: 2000
                                    stepSize: 50
                                    editable: true
                                }
                                Caption { text: qsTr("milliseconds between checks for new tags") }
                            }
                            Label { text: qsTr("Block byte order") }
                            OutlinedComboBox {
                                id: byteOrder
                                Layout.fillWidth: true
                                model: [qsTr("Reversed (FEIG reader default)"), qsTr("As stored on the tag")]
                            }
                        }
                        OutlinedCheckBox { id: autoStart; text: qsTr("Start reading when Retagger opens") }
                        OutlinedCheckBox { id: logCommunication; text: qsTr("Log reader communication to reader-communication.log") }
                        Caption {
                            Layout.fillWidth: true
                            visible: backend.demo
                            text: qsTr("This session was started with --demo and uses the simulated reader whatever is chosen here.")
                            color: win.warningColor
                        }
                        TextEdit {
                            objectName: "testResult"
                            Layout.fillWidth: true
                            text: backend.testResult
                            visible: text.length > 0
                            readOnly: true
                            selectByMouse: true
                            wrapMode: TextEdit.Wrap
                            color: win.secondaryColor
                            selectionColor: win.selectionColor
                            selectedTextColor: win.colors.highlightText
                            font: win.font
                        }
                        Caption { Layout.fillWidth: true; text: backend.status; visible: settingsEditor.opened && text.length > 0 }
                        RowLayout {
                            Layout.fillWidth: true
                            Button { text: qsTr("Test connection"); onClicked: backend.testConnection() }
                            Button { text: qsTr("Open data folder"); onClicked: backend.openDataFolder() }
                            Item { Layout.fillWidth: true }
                            Button { text: qsTr("Close"); onClicked: settingsEditor.close() }
                            PrimaryButton { objectName: "saveReader"; text: qsTr("Save"); onClicked: readerEditor.save() }
                        }
                    }
                }

                ScrollView {
                    contentWidth: availableWidth
                    clip: true
                    ColumnLayout {
                        id: formatsEditor
                        width: parent.width
                        spacing: 10
                        function load() {
                            const s = backend.settings
                            itg16.checked = s.itg16
                            itgHeaders.text = s.itgHeaders
                            techLogic.checked = s.techLogic
                            tlLayout.currentIndex = Math.max(0, tlLayout.indexOfValue(s.techLogicLayout))
                            finalCharacter.currentIndex = Math.max(0, finalCharacter.indexOfValue(s.finalCharacter))
                            barcodeLength.value = s.barcodeLength
                            barcodePrefix.text = s.barcodePrefix
                            checkDigit.checked = s.checkDigit
                        }
                        function save() {
                            backend.saveSettings({itg16: itg16.checked, itgHeaders: itgHeaders.text, techLogic: techLogic.checked,
                                                  techLogicLayout: tlLayout.currentValue, finalCharacter: finalCharacter.currentValue,
                                                  barcodeLength: barcodeLength.value, barcodePrefix: barcodePrefix.text,
                                                  checkDigit: checkDigit.checked})
                        }
                        Caption {
                            Layout.fillWidth: true
                            text: qsTr("Barcode rules decide which decoded item IDs are written, and pick the Tech Logic layout when the bytes can be read more than one way.")
                        }
                        SettingsGroup {
                            title: qsTr("ITG 16")
                            OutlinedCheckBox { id: itg16; text: qsTr("Convert ITG 16 tags") }
                            RowLayout {
                                Label { text: qsTr("Header byte values") }
                                OutlinedTextField { id: itgHeaders; Layout.preferredWidth: 140; Accessible.name: qsTr("ITG 16 header byte values") }
                            }
                            Caption { Layout.fillWidth: true; text: qsTr("Hexadecimal values allowed in byte 0, separated by commas. The item ID is ASCII in bytes 4 to 19.") }
                        }
                        SettingsGroup {
                            title: qsTr("Tech Logic Item")
                            OutlinedCheckBox { id: techLogic; text: qsTr("Convert Tech Logic tags") }
                            GridLayout {
                                columns: 2
                                columnSpacing: 12
                                Label { text: qsTr("Layout") }
                                OutlinedComboBox {
                                    id: tlLayout
                                    Layout.preferredWidth: 280
                                    textRole: "text"
                                    valueRole: "value"
                                    model: [{text: qsTr("Automatic (use barcode rules)"), value: "auto"},
                                            {text: qsTr("6.5 bytes"), value: "6.5"},
                                            {text: qsTr("7 bytes"), value: "7"}]
                                }
                                Label { text: qsTr("Final character") }
                                OutlinedComboBox {
                                    id: finalCharacter
                                    Layout.preferredWidth: 280
                                    textRole: "text"
                                    valueRole: "value"
                                    model: [{text: qsTr("Automatic (use barcode rules)"), value: "auto"},
                                            {text: qsTr("Yes, last character in 6 bits"), value: "on"},
                                            {text: qsTr("No, plain number"), value: "off"}]
                                }
                            }
                            Caption { Layout.fillWidth: true; text: qsTr("Tech Logic stores the barcode as a number in bytes 12 to 19, so leading zeros are restored to the barcode length below.") }
                        }
                        SettingsGroup {
                            title: qsTr("Barcode rules")
                            GridLayout {
                                columns: 2
                                columnSpacing: 12
                                Label { text: qsTr("Length") }
                                RowLayout {
                                    OutlinedSpinBox { id: barcodeLength; from: 0; to: 32; editable: true }
                                    Caption { text: qsTr("characters (0 accepts any length)") }
                                }
                                Label { text: qsTr("Starts with") }
                                OutlinedTextField {
                                    id: barcodePrefix
                                    Layout.preferredWidth: 140
                                    placeholderText: qsTr("Any")
                                    Accessible.name: qsTr("Barcode prefix")
                                }
                            }
                            OutlinedCheckBox { id: checkDigit; text: qsTr("Last digit is a mod-10 library check digit") }
                        }
                        Caption { Layout.fillWidth: true; text: backend.status; visible: settingsEditor.opened && text.length > 0 }
                        RowLayout {
                            Layout.fillWidth: true
                            Item { Layout.fillWidth: true }
                            Button { text: qsTr("Close"); onClicked: settingsEditor.close() }
                            PrimaryButton { objectName: "saveFormats"; text: qsTr("Save"); onClicked: formatsEditor.save() }
                        }
                    }
                }

                ScrollView {
                    contentWidth: availableWidth
                    clip: true
                    ColumnLayout {
                        id: isoEditor
                        width: parent.width
                        spacing: 10
                        function load() {
                            const s = backend.settings
                            ownerInstitution.text = s.ownerInstitution
                            afiMode.currentIndex = Math.max(0, afiMode.indexOfValue(s.afiMode))
                            afiSecured.text = s.afiSecured
                            afiLoan.text = s.afiLoan
                        }
                        function save() {
                            backend.saveSettings({ownerInstitution: ownerInstitution.text, afiMode: afiMode.currentValue,
                                                  afiSecured: afiSecured.text, afiLoan: afiLoan.text})
                        }
                        Caption {
                            Layout.fillWidth: true
                            text: qsTr("Converted tags get ISO 28560-2 data with DSFID 06: the item ID as the primary item identifier, followed by the owner institution when you enter one. Retagger never locks tag memory.")
                        }
                        GridLayout {
                            columns: 2
                            columnSpacing: 12
                            rowSpacing: 8
                            Layout.fillWidth: true
                            Label { text: qsTr("Owner institution (ISIL)") }
                            OutlinedTextField {
                                id: ownerInstitution
                                Layout.fillWidth: true
                                placeholderText: qsTr("Optional")
                                Accessible.name: qsTr("Owner institution ISIL")
                            }
                            Label { text: qsTr("Security (AFI) after conversion") }
                            OutlinedComboBox {
                                id: afiMode
                                Layout.fillWidth: true
                                textRole: "text"
                                valueRole: "value"
                                model: [{text: qsTr("In the library (secured)"), value: "secured"},
                                        {text: qsTr("On loan (unsecured)"), value: "loan"},
                                        {text: qsTr("Keep the tag's current state"), value: "keep"}]
                            }
                            Label { text: qsTr("AFI in the library") }
                            OutlinedTextField { id: afiSecured; Layout.preferredWidth: 70; maximumLength: 4; Accessible.name: qsTr("AFI in the library") }
                            Label { text: qsTr("AFI on loan") }
                            OutlinedTextField { id: afiLoan; Layout.preferredWidth: 70; maximumLength: 4; Accessible.name: qsTr("AFI on loan") }
                        }
                        Caption {
                            Layout.fillWidth: true
                            text: qsTr("07 and C2 are the ISO 28560 values. Match what your security gates and returns machine expect. \"Keep\" treats the legacy on-loan values 9D, C2, 91 and D7 as on loan.")
                        }
                        Caption { Layout.fillWidth: true; text: backend.status; visible: settingsEditor.opened && text.length > 0 }
                        RowLayout {
                            Layout.fillWidth: true
                            Item { Layout.fillWidth: true }
                            Button { text: qsTr("Close"); onClicked: settingsEditor.close() }
                            PrimaryButton { objectName: "saveIso"; text: qsTr("Save"); onClicked: isoEditor.save() }
                        }
                    }
                }

                ScrollView {
                    contentWidth: availableWidth
                    clip: true
                    ColumnLayout {
                        id: soundEditor
                        width: parent.width
                        spacing: 10
                        property string successSound
                        property string errorSound
                        function load() {
                            const s = backend.settings
                            sounds.checked = s.sounds
                            noticeSound.checked = s.noticeSound
                            successSound = s.successSound
                            errorSound = s.errorSound
                        }
                        function save() {
                            backend.saveSettings({sounds: sounds.checked, noticeSound: noticeSound.checked,
                                                  successSound: successSound, errorSound: errorSound})
                        }
                        function fileName(path) {
                            return path ? path.replace(/^.*[\\/]/, "") : qsTr("Built-in")
                        }
                        OutlinedCheckBox { id: sounds; text: qsTr("Play sounds") }
                        OutlinedCheckBox {
                            id: noticeSound
                            enabled: sounds.checked
                            text: qsTr("Play a short tone for tags that are already ISO or only read")
                        }
                        GridLayout {
                            columns: 4
                            columnSpacing: 10
                            rowSpacing: 8
                            enabled: sounds.checked
                            Label { text: qsTr("Converted") }
                            Label { Layout.fillWidth: true; text: soundEditor.fileName(soundEditor.successSound); elide: Text.ElideMiddle }
                            Button { text: qsTr("Choose…"); onClicked: { soundDialog.key = "successSound"; soundDialog.open() } }
                            Button { text: qsTr("Built-in"); enabled: soundEditor.successSound.length > 0; onClicked: soundEditor.successSound = "" }
                            Label { text: qsTr("Problem") }
                            Label { Layout.fillWidth: true; text: soundEditor.fileName(soundEditor.errorSound); elide: Text.ElideMiddle }
                            Button { text: qsTr("Choose…"); onClicked: { soundDialog.key = "errorSound"; soundDialog.open() } }
                            Button { text: qsTr("Built-in"); enabled: soundEditor.errorSound.length > 0; onClicked: soundEditor.errorSound = "" }
                        }
                        Caption { Layout.fillWidth: true; text: qsTr("Save, then try the saved sounds:") }
                        RowLayout {
                            Button { text: qsTr("Play converted"); onClicked: backend.playSound("success") }
                            Button { text: qsTr("Play already ISO"); onClicked: backend.playSound("notice") }
                            Button { text: qsTr("Play problem"); onClicked: backend.playSound("error") }
                        }
                        Caption { Layout.fillWidth: true; text: backend.status; visible: settingsEditor.opened && text.length > 0 }
                        RowLayout {
                            Layout.fillWidth: true
                            Item { Layout.fillWidth: true }
                            Button { text: qsTr("Close"); onClicked: settingsEditor.close() }
                            PrimaryButton { objectName: "saveSound"; text: qsTr("Save"); onClicked: soundEditor.save() }
                        }
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    Label { text: qsTr("Theme"); font.bold: true }
                    GridLayout {
                        Layout.fillWidth: true
                        columns: 2
                        columnSpacing: 10
                        rowSpacing: 6
                        Repeater {
                            model: backend.themes
                            delegate: AbstractButton {
                                id: tile
                                required property var modelData
                                readonly property bool selected: backend.themeId === modelData.id
                                objectName: "theme-" + modelData.id
                                Layout.fillWidth: true
                                Layout.preferredWidth: 240
                                implicitHeight: Math.max(70, contentItem.implicitHeight + 2 * padding)
                                padding: 6
                                text: modelData.name
                                Accessible.role: Accessible.RadioButton
                                Accessible.checked: selected
                                onClicked: backend.saveTheme(modelData.id)
                                background: Rectangle {
                                    radius: 5
                                    color: tile.modelData.background
                                    border.width: tile.selected || tile.activeFocus ? 2 : 1
                                    border.color: tile.selected || tile.hovered || tile.activeFocus
                                                  ? win.selectionColor : win.colors.outline
                                }
                                contentItem: Column {
                                    spacing: 4
                                    Label {
                                        width: parent.width
                                        text: tile.text
                                        color: tile.modelData.text
                                        font.bold: tile.selected
                                        elide: Text.ElideRight
                                        rightPadding: 22
                                        Label {
                                            anchors.right: parent.right
                                            text: "✓"
                                            color: tile.modelData.accent
                                            visible: tile.selected
                                        }
                                    }
                                    Rectangle {
                                        width: parent.width
                                        height: 35
                                        radius: 2
                                        color: tile.modelData.surface
                                        border.color: tile.modelData.grid
                                        Rectangle {
                                            x: 1; y: 1
                                            width: parent.width - 2
                                            height: 11
                                            color: tile.modelData.header
                                        }
                                        Repeater {
                                            model: 3
                                            delegate: Row {
                                                required property int index
                                                x: 7
                                                y: 5 + 11 * index
                                                spacing: 10
                                                Rectangle {
                                                    width: 34; height: 3
                                                    color: index === 0 ? tile.modelData.accent : tile.modelData.secondary
                                                }
                                                Rectangle {
                                                    width: [46, 88, 66][index]; height: 3
                                                    color: index === 0 ? tile.modelData.accent : tile.modelData.text
                                                }
                                            }
                                        }
                                        Rectangle {
                                            anchors.right: parent.right
                                            anchors.rightMargin: 7
                                            y: 16
                                            width: 32; height: 14
                                            radius: 2
                                            color: tile.modelData.accent
                                        }
                                    }
                                }
                            }
                        }
                    }
                    Item { Layout.fillHeight: true }
                    Button {
                        Layout.alignment: Qt.AlignRight
                        text: qsTr("Close")
                        onClicked: settingsEditor.close()
                    }
                }

                ColumnLayout {
                    id: aboutPage
                    readonly property var licenseLines: backend.licenseText.trim().split("\n")
                    Layout.fillWidth: true
                    RowLayout {
                        Layout.alignment: Qt.AlignHCenter
                        spacing: 8
                        Image {
                            Layout.preferredWidth: 36
                            Layout.preferredHeight: 36
                            sourceSize: Qt.size(72, 72)
                            fillMode: Image.PreserveAspectFit
                            source: "qrc:/retagger.png"
                        }
                        Label { text: qsTr("Retagger"); font.pixelSize: 24; font.bold: true }
                    }
                    Label {
                        objectName: "aboutVersion"
                        Layout.alignment: Qt.AlignHCenter
                        text: qsTr("Version %1").arg(backend.version)
                    }
                    Caption {
                        Layout.fillWidth: true
                        Layout.bottomMargin: 6
                        horizontalAlignment: Text.AlignHCenter
                        text: qsTr("Rewrites ITG 16 and Tech Logic library RFID tags as ISO 28560-2.")
                    }
                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Retagger is licensed under the GNU General Public License version 3 (GPLv3).")
                        wrapMode: Text.Wrap
                    }
                    ScrollView {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Layout.preferredHeight: 240
                        contentWidth: availableWidth
                        clip: true
                        TextArea {
                            text: aboutPage.licenseLines.join("\n").trim()
                            topPadding: 10
                            bottomPadding: 10
                            leftPadding: 12
                            rightPadding: 12
                            readOnly: true
                            selectByMouse: true
                            wrapMode: TextEdit.Wrap
                            Accessible.name: qsTr("GPLv3 license text")
                        }
                    }
                    Button {
                        Layout.alignment: Qt.AlignRight
                        text: qsTr("Close")
                        onClicked: settingsEditor.close()
                    }
                }
            }
        }
    }

    Dialog {
        id: clearDialog
        title: qsTr("Clear the session results?")
        width: 430
        anchors.centerIn: Overlay.overlay
        modal: true
        background: Panel {}
        standardButtons: Dialog.Yes | Dialog.Cancel
        contentItem: Caption { text: qsTr("The list and counts are cleared. %1 keeps every result.").arg("retag-log.csv") }
        onAccepted: backend.clearResults()
    }

    Dialog {
        id: quitDialog
        width: 430
        title: qsTr("A tag is being written")
        anchors.centerIn: Overlay.overlay
        modal: true
        background: Panel {}
        standardButtons: Dialog.Yes | Dialog.Cancel
        contentItem: Caption { text: qsTr("Quitting now can leave the tag half written. Retagger finishes it the next time the tag is placed on the reader in this session only. Quit anyway?") }
        onAccepted: Qt.quit()
    }

    Dialog {
        id: helpDialog
        objectName: "help"
        title: qsTr("Retagger Help")
        width: Math.min(720, win.width - 40)
        height: Math.min(660, win.height - 40)
        focus: true
        anchors.centerIn: Overlay.overlay
        modal: true
        background: Panel {}
        standardButtons: Dialog.Close

        contentItem: ScrollView {
            id: helpScroll
            leftPadding: 14
            rightPadding: 18
            topPadding: 8
            bottomPadding: 8
            ScrollBar.vertical.policy: ScrollBar.AlwaysOn
            contentWidth: availableWidth
            clip: true

            ColumnLayout {
                width: helpScroll.availableWidth
                spacing: 12

                Repeater {
                    model: [
                        {heading: qsTr("1. Connect the reader"), body: qsTr("Install FEIG's USB driver for HF readers and plug in the FEIG reader (ID MR103, ID ISC.MR102 or similar). Copy the 64-bit feusb.dll from the driver package into the Retagger folder, next to Retagger.exe. Close other programs that use the reader, such as the returns machine software or ISOStart, because only one program can open it. Settings → Reader → Test connection shows the reader's firmware when it works, and saves every attempt in connection-test.txt next to Retagger.exe. Retagger tries bus addresses FF and 00 and both frame styles by itself and uses the one the reader answers.")},
                        {heading: qsTr("2. Check the tag settings"), body: qsTr("Settings → Tag formats sets the barcode rules: length, an optional prefix and the check digit. Retagger only writes item IDs that pass them. Tech Logic tags can be stored in a 6.5-byte or 7-byte layout, with or without a final character; Automatic picks the reading that matches the rules. Settings → ISO output sets the owner institution (ISIL) and the AFI security values written with the new data.")},
                        {heading: qsTr("3. Try it read-only first"), body: qsTr("Turn off Write ISO data to tags, then place a few known items on the reader. Each one is listed with its old format, the item ID Retagger decoded and what it would write. When the IDs match the barcodes on the items, turn writing back on.")},
                        {heading: qsTr("4. Convert tags"), body: qsTr("Place one item on the reader and wait for the chime. Retagger reads the tag, writes the item ID in ISO 28560-2 format with DSFID 06 and the chosen AFI, reads it back to check it, and lists the result. Lift the item and place the next one. Tags that are already ISO play a short tone; problems play a low buzz and say what went wrong. An item with two tags is fine: each tag is converted on its own.")},
                        {heading: qsTr("5. If something goes wrong"), body: qsTr("If an item is lifted while it is being written, put it back: Retagger finishes the conversion while it is still open. Locked tags can't be rewritten and need a new tag. Every result is saved in retag-log.csv in the data folder (Settings → Reader → Open data folder). For reader trouble, turn on Log reader communication and keep reader-communication.log for support.")},
                        {heading: qsTr("Using a PRH200 wand"), body: qsTr("FEIG ID ISC.PRH200 wands connect over Wi-Fi. Put the wand in ISO Host Mode with FEIG's ISOStart, note its IP address (FEIG's Reader Discovery Tool finds it), and make sure no other software is connected to it. In Settings → Reader choose FEIG network reader, enter the address and port (usually 10001), save, and use Test connection. Hold the wand still on the tag until the chime: writing takes a moment longer than reading. If it slips off part way, put it back on the same tag and Retagger finishes the job.")},
                        {heading: qsTr("Keyboard shortcuts"), body: qsTr("Ctrl+R   Pause or resume reading\nCtrl+,   Open Settings\nCtrl+PgUp, Ctrl+PgDn   Previous or next Settings page\nCtrl+1 to Ctrl+6   Add a simulated tag (simulated reader only)\nCtrl+0   Take all simulated tags off the reader\nCtrl+Q   Quit\nF1   Open Help")}
                    ]
                    delegate: ColumnLayout {
                        required property var modelData
                        Layout.fillWidth: true
                        Label {
                            Layout.fillWidth: true
                            text: modelData.heading
                            font.bold: true
                            wrapMode: Text.Wrap
                        }
                        Label {
                            Layout.fillWidth: true
                            text: modelData.body
                            wrapMode: Text.Wrap
                            color: win.secondaryColor
                        }
                    }
                }
            }
        }
    }
}
