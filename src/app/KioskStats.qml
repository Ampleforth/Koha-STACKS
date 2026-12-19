// Kiosk Stats: what this kiosk did over a range of days, from its log. Pick a
// preset or your own first and last day, and totals by hour, day, week or
// month; export them as CSV, or email them, from the ribbon.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import QtCore

Item {
    id: stats
    objectName: "kioskStatsPage"
    required property var app
    readonly property var sc: backend.selfCheck
    readonly property var colors: backend.colors
    property string preset: "thisWeek"
    property string from: ""
    property string to: ""
    property string grouping: "day"
    property var report: ({})
    readonly property var rows: report.rows || []
    readonly property var totals: report.totals || ({})
    readonly property var keys: ["sessions", "checkouts", "refused", "renewals", "renewalsRefused",
                                 "signInsFailed", "securityFailed", "receiptsPrinted", "receiptsEmailed", "timeouts"]
    readonly property var names: ({sessions: qsTr("Patrons"), checkouts: qsTr("Checked out"), refused: qsTr("Checkouts refused"),
                                   renewals: qsTr("Renewed"), renewalsRefused: qsTr("Renewals refused"),
                                   signInsFailed: qsTr("Failed sign-ins"), securityFailed: qsTr("Security left on"),
                                   receiptsPrinted: qsTr("Receipts printed"), receiptsEmailed: qsTr("Receipts emailed"),
                                   timeouts: qsTr("Timed out")})

    function refresh() {
        report = sc.report(from, to, grouping)
    }
    function choose(name) {
        preset = name
        presetBox.currentIndex = presetBox.indexOfValue(name)
        if (name !== "custom") {
            const range = sc.presetRange(name)
            from = range.from
            to = range.to
            fromField.text = from
            toField.text = to
        }
        refresh()
    }
    function setDays(first, last) {
        const pattern = /^\d{4}-\d{2}-\d{2}$/
        if (!pattern.test(first) || !pattern.test(last))
            return
        from = first
        to = last
        preset = "custom"
        presetBox.currentIndex = presetBox.indexOfValue("custom")
        refresh()
    }
    // From the ribbon.
    function exportReport() { exportDialog.open() }
    function emailReport() { sc.emailReport(from, to, grouping) }

    Component.onCompleted: choose("thisWeek")
    // The log grows while the kiosk runs: fresh numbers each time the page opens.
    Connections {
        target: backend
        function onPageChanged() {
            if (backend.page === "kioskstats")
                stats.refresh()
        }
    }

    FileDialog {
        id: exportDialog
        title: qsTr("Export the report")
        fileMode: FileDialog.SaveFile
        defaultSuffix: "csv"
        nameFilters: [qsTr("CSV for Excel (*.csv)")]
        currentFolder: StandardPaths.writableLocation(StandardPaths.DocumentsLocation)
        selectedFile: currentFolder + "/" + qsTr("Kiosk report %1 to %2").arg(stats.from).arg(stats.to) + ".csv"
        onAccepted: stats.sc.exportReport(selectedFile, stats.from, stats.to, stats.grouping)
    }

    ScrollView {
        anchors.fill: parent
        contentWidth: availableWidth
        clip: true
        ColumnLayout {
            width: parent.width
            spacing: 12

            // ---- The range and the grouping ----------------------------------
            Panel {
                Layout.fillWidth: true
                implicitHeight: filters.implicitHeight + 28
                RowLayout {
                    id: filters
                    anchors.fill: parent
                    anchors.margins: 14
                    spacing: 12
                    Label { text: qsTr("Period") }
                    ComboBox {
                        id: presetBox
                        objectName: "statsPreset"
                        Layout.preferredWidth: 160
                        textRole: "text"
                        valueRole: "value"
                        model: [{value: "today", text: qsTr("Today")}, {value: "yesterday", text: qsTr("Yesterday")},
                                {value: "thisWeek", text: qsTr("This week")}, {value: "lastWeek", text: qsTr("Last week")},
                                {value: "thisMonth", text: qsTr("This month")}, {value: "lastMonth", text: qsTr("Last month")},
                                {value: "thisYear", text: qsTr("This year")}, {value: "lastYear", text: qsTr("Last year")},
                                {value: "custom", text: qsTr("Custom")}]
                        Component.onCompleted: currentIndex = indexOfValue(stats.preset)
                        onActivated: stats.choose(currentValue)
                    }
                    Label { text: qsTr("From") }
                    TextField {
                        id: fromField
                        objectName: "statsFrom"
                        Layout.preferredWidth: 120
                        placeholderText: "yyyy-mm-dd"
                        inputMask: "9999-99-99"
                        Accessible.name: qsTr("First day")
                        onEditingFinished: stats.setDays(text, toField.text)
                    }
                    Label { text: qsTr("to") }
                    TextField {
                        id: toField
                        objectName: "statsTo"
                        Layout.preferredWidth: 120
                        placeholderText: "yyyy-mm-dd"
                        inputMask: "9999-99-99"
                        Accessible.name: qsTr("Last day")
                        onEditingFinished: stats.setDays(fromField.text, text)
                    }
                    Item { Layout.preferredWidth: 12 }
                    Label { text: qsTr("Totals by") }
                    Repeater {
                        model: [{value: "hour", text: qsTr("Hour")}, {value: "day", text: qsTr("Day")},
                                {value: "week", text: qsTr("Week")}, {value: "month", text: qsTr("Month")}]
                        delegate: SegmentButton {
                            required property var modelData
                            objectName: "group-" + modelData.value
                            text: modelData.text
                            checked: stats.grouping === modelData.value
                            onClicked: {
                                stats.grouping = modelData.value
                                stats.refresh()
                            }
                        }
                    }
                    Item { Layout.fillWidth: true }
                }
            }

            // ---- The totals ----------------------------------------------------
            GridLayout {
                Layout.fillWidth: true
                columns: Math.max(2, Math.min(5, Math.floor(width / 190)))
                columnSpacing: 10
                rowSpacing: 10
                Repeater {
                    model: stats.keys
                    delegate: Panel {
                        required property string modelData
                        objectName: "total-" + modelData
                        Layout.fillWidth: true
                        implicitHeight: tile.implicitHeight + 24
                        ColumnLayout {
                            id: tile
                            anchors.fill: parent
                            anchors.margins: 12
                            spacing: 0
                            Label {
                                objectName: "totalValue"
                                text: Number(stats.totals[modelData] || 0).toLocaleString(Qt.locale(), "f", 0)
                                font.pixelSize: 28
                                font.weight: Font.DemiBold
                            }
                            Caption { text: stats.names[modelData] }
                        }
                    }
                }
            }

            // ---- Checked out, as bars --------------------------------------------
            Panel {
                Layout.fillWidth: true
                implicitHeight: 300
                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 14
                    spacing: 6
                    Label {
                        text: stats.grouping === "hour" ? qsTr("Checked out by hour")
                              : stats.grouping === "week" ? qsTr("Checked out by week")
                              : stats.grouping === "month" ? qsTr("Checked out by month") : qsTr("Checked out by day")
                        font.weight: Font.DemiBold
                    }
                    Caption {
                        visible: stats.grouping === "hour"
                        text: qsTr("Hours when nothing happened are left out.")
                    }
                    Item {
                        id: plot
                        objectName: "statsChart"
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        readonly property real axisWidth: 40
                        readonly property real labelHeight: 22
                        readonly property int peak: stats.rows.reduce((most, row) => Math.max(most, row.checkouts || 0), 0)
                        // Gridlines at round steps.
                        readonly property int step: {
                            const raw = Math.max(1, peak) / 4
                            const power = Math.pow(10, Math.floor(Math.log10(raw)))
                            for (const factor of [1, 2, 5, 10])
                                if (raw <= factor * power)
                                    return Math.max(1, factor * power)
                            return Math.max(1, 10 * power)
                        }
                        readonly property int ceiling: Math.max(step, Math.ceil(Math.max(1, peak) / step) * step)
                        readonly property real plotHeight: height - labelHeight
                        Repeater {
                            model: Math.floor(plot.ceiling / plot.step) + 1
                            delegate: Item {
                                required property int index
                                readonly property real y0: plot.plotHeight - plot.plotHeight * (index * plot.step) / plot.ceiling
                                x: 0
                                y: y0
                                width: plot.width
                                Rectangle {
                                    x: plot.axisWidth
                                    width: plot.width - plot.axisWidth
                                    height: 1
                                    color: index === 0 ? stats.colors.secondary : Qt.alpha(stats.colors.grid, 0.8)
                                }
                                Label {
                                    anchors.right: parent.left
                                    anchors.rightMargin: -plot.axisWidth + 8
                                    anchors.verticalCenter: parent.top
                                    text: Number(index * plot.step).toLocaleString(Qt.locale(), "f", 0)
                                    font.pixelSize: 11
                                    color: stats.colors.secondary
                                }
                            }
                        }
                        Flickable {
                            id: barsFlick
                            x: plot.axisWidth
                            width: plot.width - plot.axisWidth
                            height: plot.height
                            contentWidth: Math.max(width, bars.implicitWidth)
                            clip: true
                            boundsBehavior: Flickable.StopAtBounds
                            flickableDirection: Flickable.HorizontalFlick
                            ScrollBar.horizontal: ScrollBar { policy: barsFlick.contentWidth > barsFlick.width ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff }
                            Row {
                                id: bars
                                readonly property real slot: Math.max(14, barsFlick.width / Math.max(1, stats.rows.length))
                                // Labels on every nth bar, so they never collide.
                                readonly property int labelEvery: Math.max(1, Math.ceil((stats.grouping === "hour" ? 96 : 72) / slot))
                                height: plot.height
                                Repeater {
                                    model: stats.rows
                                    delegate: Item {
                                        id: column
                                        required property var modelData
                                        required property int index
                                        width: bars.slot
                                        height: plot.height
                                        readonly property int value: modelData.checkouts || 0
                                        // The whole column is the hover target, not just the bar.
                                        MouseArea { id: hover; anchors.fill: parent; hoverEnabled: true }
                                        Rectangle {
                                            // At least 2px of surface between bars, at most 40px wide, with
                                            // a 4px rounded top on the baseline.
                                            width: Math.min(40, parent.width - 2)
                                            x: (parent.width - width) / 2
                                            height: column.value > 0 ? Math.max(2, plot.plotHeight * column.value / plot.ceiling) : 0
                                            y: plot.plotHeight - height
                                            topLeftRadius: 4
                                            topRightRadius: 4
                                            color: hover.containsMouse ? Qt.darker(stats.colors.accent, 1.15) : stats.colors.accent
                                        }
                                        Label {
                                            visible: column.index % bars.labelEvery === 0
                                            x: 2
                                            y: plot.plotHeight + 4
                                            width: bars.slot * bars.labelEvery - 4
                                            // By hour, the day too where a new one starts.
                                            readonly property string day: column.modelData.start.slice(0, 10)
                                            readonly property var earlier: stats.rows[column.index - bars.labelEvery]
                                            text: stats.grouping === "hour"
                                                  ? (earlier && earlier.start.slice(0, 10) === day ? ""
                                                     : Qt.locale().toString(new Date(day + "T00:00:00"), "MMM d") + ", ")
                                                    + column.modelData.start.slice(11, 13) + ":00"
                                                  : stats.grouping === "month" ? Qt.locale().toString(new Date(column.modelData.start), "MMM yyyy")
                                                  : Qt.locale().toString(new Date(column.modelData.start), "MMM d")
                                            font.pixelSize: 11
                                            color: stats.colors.secondary
                                            elide: Text.ElideRight
                                        }
                                        ToolTip.visible: hover.containsMouse
                                        ToolTip.delay: 0
                                        ToolTip.text: column.modelData.period + "\n" + qsTr("%n checked out", "", column.value)
                                    }
                                }
                            }
                        }
                        Caption {
                            anchors.centerIn: parent
                            visible: stats.report.empty === true
                            text: qsTr("Nothing logged in these days.")
                        }
                    }
                }
            }

            // ---- Every number, as a table, and why checkouts were refused -------
            RowLayout {
                Layout.fillWidth: true
                spacing: 12
                Panel {
                    Layout.fillWidth: true
                    Layout.alignment: Qt.AlignTop
                    implicitHeight: table.implicitHeight + 28
                    ColumnLayout {
                        id: table
                        anchors.fill: parent
                        anchors.margins: 14
                        spacing: 0
                        Label { text: qsTr("Totals"); font.weight: Font.DemiBold; Layout.bottomMargin: 8 }
                        ScrollView {
                            id: tableScroll
                            // The period, then a column for each count.
                            readonly property real rowWidth: Math.max(availableWidth, 210 + stats.keys.length * 92)
                            Layout.fillWidth: true
                            implicitHeight: Math.min(tableRows.implicitHeight, 520)
                            contentWidth: rowWidth
                            clip: true
                            Column {
                                id: tableRows
                                width: tableScroll.rowWidth
                                GridRow {
                                    heading: true
                                    width: tableScroll.rowWidth
                                    height: 44
                                    Row {
                                        id: headerRow
                                        anchors.verticalCenter: parent.verticalCenter
                                        Label { width: 210; leftPadding: 8; text: qsTr("Period"); font.weight: Font.DemiBold; elide: Text.ElideRight }
                                        Repeater {
                                            model: stats.keys
                                            delegate: Label {
                                                required property string modelData
                                                width: 92
                                                rightPadding: 8
                                                horizontalAlignment: Text.AlignRight
                                                text: stats.names[modelData]
                                                font.weight: Font.DemiBold
                                                font.pixelSize: 12
                                                wrapMode: Text.Wrap
                                                maximumLineCount: 2
                                                elide: Text.ElideRight
                                            }
                                        }
                                    }
                                }
                                Repeater {
                                    model: stats.rows
                                    delegate: GridRow {
                                        required property var modelData
                                        required property int index
                                        alternate: index % 2 === 1
                                        width: tableScroll.rowWidth
                                        height: 30
                                        Row {
                                            id: rowCells
                                            anchors.verticalCenter: parent.verticalCenter
                                            Label { width: 210; leftPadding: 8; text: modelData.period; elide: Text.ElideRight }
                                            Repeater {
                                                model: stats.keys
                                                delegate: Label {
                                                    required property string modelData
                                                    width: 92
                                                    rightPadding: 8
                                                    horizontalAlignment: Text.AlignRight
                                                    readonly property int count: rowCells.parent.modelData[modelData] || 0
                                                    text: count > 0 ? Number(count).toLocaleString(Qt.locale(), "f", 0) : "–"
                                                    color: count > 0 ? stats.colors.text : stats.colors.secondary
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
                Panel {
                    Layout.preferredWidth: 320
                    Layout.alignment: Qt.AlignTop
                    implicitHeight: reasons.implicitHeight + 28
                    ColumnLayout {
                        id: reasons
                        anchors.fill: parent
                        anchors.margins: 14
                        spacing: 6
                        Label { text: qsTr("Why checkouts were refused"); font.weight: Font.DemiBold }
                        Caption {
                            visible: (stats.report.reasons || []).length === 0
                            text: qsTr("None were refused.")
                        }
                        Repeater {
                            model: stats.report.reasons || []
                            delegate: RowLayout {
                                required property var modelData
                                Layout.fillWidth: true
                                Label { Layout.fillWidth: true; text: modelData.text; wrapMode: Text.Wrap }
                                Label { text: Number(modelData.count).toLocaleString(Qt.locale(), "f", 0); font.weight: Font.DemiBold }
                            }
                        }
                    }
                }
            }

            Caption {
                Layout.fillWidth: true
                text: stats.sc.status
                visible: text.length > 0
            }
            Caption {
                Layout.fillWidth: true
                text: qsTr("These are this kiosk's numbers (%1), from its log in the data folder. Items are logged by barcode and title; patrons never are.").arg(stats.sc.kioskName)
            }
        }
    }
}
