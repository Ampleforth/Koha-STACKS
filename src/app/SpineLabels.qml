import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs

// Spine Labels, which was Chiroprinter: scan barcodes, look the items up in
// Koha, choose each one's template, review the text and print. Templates
// belong to branches, matched by Koha's home library code.
Item {
    id: win
    required property var app
    readonly property var labels: backend.labels
    readonly property var colors: backend.colors
    function fieldColor(index) {
        return colors.fields[index % colors.fields.length]
    }
    readonly property color backgroundColor: colors.background
    readonly property color surfaceColor: colors.surface
    readonly property color alternateColor: colors.background
    readonly property color tableHeaderColor: colors.header
    readonly property color activeColor: Qt.tint(colors.header, Qt.alpha(colors.accent, colors.light ? 0.12 : 0.16))
    readonly property color gridColor: colors.grid
    readonly property color foregroundColor: colors.text
    readonly property color secondaryColor: colors.secondary
    readonly property color selectionColor: colors.accent
    readonly property color ruleOperatorColor: colors.ruleOperator
    readonly property color editColor: colors.edit
    readonly property color copyColor: colors.copy
    readonly property color dangerColor: colors.remove

    // For STACKS: the status bar, the start screen and the ribbon.
    readonly property int queueCount: queued.length
    readonly property string statusText: labels.busy ? labels.status
        : batchBusy ? qsTr("%1 of %2 looked up").arg(countFinished).arg(results.length)
        : reviewJobs.length && mode === 1 ? qsTr("%Ln label(s) ready to print", "", reviewJobs.length)
        : labels.status
    readonly property bool canPrint: mode === 1 && reviewJobs.length > 0
    readonly property bool hasBranch: !!branchId
    readonly property bool editing: editor.opened || branchEditor.opened || cloneDialog.opened || deleteDialog.opened
        || deleteBranchDialog.opened || newBatchDialog.opened || exportBranchPicker.opened || importReview.opened
    function newBatch() {
        if (queued.length || reviewJobs.length)
            newBatchDialog.open()
        else
            resetBatch()
    }
    function review() {
        if (mode !== 0)
            goTo(0)
        prepareReview()
    }
    function printBatch() {
        if (canPrint)
            confirmation.printLabels()
    }
    function newTemplate() {
        if (branchId) {
            goTo(2)
            editor.edit(labels.newTemplate())
        }
    }
    function addBranch() {
        goTo(3)
        branchEditor.edit({})
    }
    function importTemplates() { importConfigDialog.open() }
    function exportTemplates() { exportBranchPicker.choose() }
    function focusBarcode() {
        stage = 0
        goTo(0)
        barcode.forceActiveFocus()
        barcode.selectAll()
    }

    readonly property var fictionalLabelRecord: ({CS: "027.4794 ORL 2018", AJ: "The Branch Book", AB: "100012345", AQ: "MAIN", AP: "MAIN",
        BG: "MAIN", CR: "NONFICTION", CK: "001", ZL: "STACKS", LOCATION: "STACKS", TYPE: "BOOK",
        AUTHOR: "Garcia, Elena", "AUTHOR.last": "Garcia", "AUTHOR.first": "Elena", "AUTHOR.initial": "E", "AUTHOR.cutter": "GAR",
        SUBJECT: "Jones, Isabel", "SUBJECT.last": "Jones", "SUBJECT.cutter": "JON",
        "TITLE.first": labels.firstTitleWord("The Branch Book", labels.skippedTitleWords),
        SERIES: "Library Stories", "SERIES.volume": "2", YEAR: "2018",
        COPY: "1", ISSUE: "3", "AR.level": "4.2", "AR.points": "1"})

    property int mode: 0
    property int stage: 0
    property string branchId: ""
    property var queued: []
    property var results: []
    property var selected: Object.create(null)
    property var reviewJobs: []
    property bool autoQuery: true
    property bool batchBusy: false
    readonly property int countFinished: results.filter(row => row.done).length
    property string currentBarcode: ""
    property string batchNote: ""
    readonly property var branches: alphabeticalByName(labels.branches)
    readonly property var branch: branches.find(entry => entry.id === branchId) || ({})
    readonly property var templates: alphabeticalByName(branch.templates || [])
    readonly property bool canReview: !batchBusy && results.length > 0 && results.every(row =>
        optionsFor(row.record).some(label => label.id === selected[row.barcode]))

    function selectBranch(id) {
        branchId = id
    }

    function alphabeticalByName(entries) {
        return Array.from(entries).sort((left, right) =>
            left.name.toLocaleLowerCase().localeCompare(right.name.toLocaleLowerCase()))
    }

    function resetBatch() {
        queued = []
        results = []
        selected = Object.create(null)
        reviewJobs = []
        batchNote = ""
        stage = 0
        barcode.clear()
        labels.clearItem()
        goTo(0)
    }

    function queueInput() {
        const value = barcode.text.trim()
        if (!value)
            return
        if (queued.includes(value)) {
            batchNote = qsTr("Barcode %1 is already in the queue.").arg(value)
        } else {
            queued = queued.concat([value])
            batchNote = ""
        }
        barcode.clear()
    }

    function addBarcode() {
        queueInput()
        if (autoQuery)
            startQueries(false)
        barcode.forceActiveFocus()
    }

    function submit() {
        if (batchBusy)
            return
        queueInput()
        if (!queued.length)
            return
        stage = 1
        startQueries(true)
    }

    function startQueries(retryFailures) {
        const previous = results
        results = queued.map(value => {
            const row = previous.find(entry => entry.barcode === value)
            return row && !(retryFailures && row.error) ? row
                : {barcode: value, record: {}, error: "", done: false}
        })
        if (!batchBusy && results.some(row => !row.done)) {
            batchBusy = true
            fetchNext()
        }
    }

    readonly property bool needsSignIn: labels.source === "koha" && labels.kohaConfigured && !labels.kohaSignedIn

    function fetchNext() {
        const pending = results.find(row => !row.done)
        if (!pending) {
            batchBusy = false
            return
        }
        // Nobody signed in, or Koha ended the session on the way: carry on
        // after signing in.
        if (needsSignIn) {
            batchBusy = false
            app.signInToKoha(() => startQueries(false), () => {
                results = results.map(row => row.done ? row
                    : {barcode: row.barcode, record: {}, error: qsTr("Sign in to Koha first."), done: true})
            })
            return
        }
        currentBarcode = pending.barcode
        labels.lookup(currentBarcode)
    }

    function branchFor(record) {
        const code = String(record.AQ || "").trim().toUpperCase()
        if (!code)
            return null
        const matches = labels.branches.filter(entry => entry.name.trim().toUpperCase() === code)
        return matches.length === 1 ? matches[0] : null
    }

    function optionsFor(record) {
        const matchedBranch = record.AB ? branchFor(record) : null
        return matchedBranch ? alphabeticalByName(labels.matchingTemplates(matchedBranch.templates || [], record)) : []
    }

    function selectTemplate(value, id) {
        const choices = Object.assign(Object.create(null), selected)
        choices[value] = id
        selected = choices
    }

    function removeResult(value) {
        results = results.filter(row => row.barcode !== value)
        queued = queued.filter(entry => entry !== value)
        const choices = Object.assign(Object.create(null), selected)
        delete choices[value]
        selected = choices
        reviewJobs = reviewJobs.filter(job => job.barcode !== value)
    }

    function prepareReview() {
        if (!canReview)
            return
        reviewJobs = results.map(row => {
            const label = optionsFor(row.record).find(entry => entry.id === selected[row.barcode])
            const previous = reviewJobs.find(job => job.barcode === row.barcode && job.label.id === label.id)
            return {barcode: row.barcode, title: row.record.AJ || row.barcode, label: label,
                    lines: previous ? previous.lines : labels.resolve(label, row.record).map(line => Object.assign({}, line))}
        })
        goTo(1)
    }

    function goTo(page) {
        mode = page
        if (page === 0 && stage === 0)
            barcode.forceActiveFocus()
    }

    Connections {
        target: backend.labels
        function onLookupFinished(item, error) {
            if (!win.batchBusy)
                return
            // Asked again after signing in, when Koha ended the session.
            if (!win.needsSignIn)
                win.results = win.results.map(row => row.barcode === win.currentBarcode
                    ? {barcode: row.barcode, record: item, error: error, done: true} : row)
            Qt.callLater(win.fetchNext)
        }
    }

    Component.onCompleted: {
        if (branches.length)
            branchId = branches[0].id
        barcode.forceActiveFocus()
    }

    Shortcut {
        sequence: "Ctrl+L"
        enabled: backend.page === "labels" && !win.batchBusy && !win.editing && !win.app.dialogOpen
        onActivated: win.focusBarcode()
    }
    Shortcut {
        sequence: "Ctrl+P"
        enabled: backend.page === "labels" && win.canPrint && !win.editing && !win.app.dialogOpen
        onActivated: win.printBatch()
    }

    component GridHeader: GridRow {
        id: header
        property string leading
        property string middle
        property real middleWidth: 0
        property real actionWidth: 72
        heading: true
        implicitHeight: 36
        RowLayout {
            anchors.fill: parent
            spacing: 0
            Label {
                Layout.fillWidth: true
                Layout.leftMargin: 12
                text: header.leading
                color: win.secondaryColor
                font.bold: true
            }
            GridDivider { visible: !!header.middle }
            Label {
                visible: !!header.middle
                Layout.preferredWidth: header.middleWidth - 24
                Layout.leftMargin: 12
                Layout.rightMargin: 12
                text: header.middle
                color: win.secondaryColor
                font.bold: true
            }
            GridDivider {}
            Label {
                Layout.preferredWidth: header.actionWidth
                text: qsTr("Actions")
                color: win.secondaryColor
                font.bold: true
                horizontalAlignment: Text.AlignHCenter
            }
        }
    }

    component BranchTableRow: GridRow {
        id: branchRow
        property string branchName
        signal rename()
        signal remove()
        implicitHeight: 50
        RowLayout {
            anchors.fill: parent
            spacing: 0
            Label {
                Layout.fillWidth: true
                Layout.leftMargin: 12
                Layout.rightMargin: 12
                text: branchRow.branchName
                elide: Text.ElideRight
            }
            GridDivider {}
            ActionIcon {
                Layout.preferredWidth: 55
                Layout.fillHeight: true
                icon.source: "qrc:/icons/pencil.svg"
                icon.color: win.editColor
                Accessible.name: qsTr("Rename branch %1").arg(branchRow.branchName)
                hint: qsTr("Rename")
                enabled: !win.batchBusy
                onClicked: branchRow.rename()
            }
            GridDivider {}
            ActionIcon {
                objectName: "removeBranch"
                Layout.preferredWidth: 56
                Layout.fillHeight: true
                icon.source: "qrc:/icons/trash.svg"
                icon.color: win.dangerColor
                Accessible.name: qsTr("Delete branch %1").arg(branchRow.branchName)
                hint: qsTr("Delete branch")
                enabled: !win.batchBusy
                onClicked: branchRow.remove()
            }
        }
    }

    component QueryProgress: RowLayout {
        BusyIndicator { running: parent.visible; Layout.preferredHeight: 32; Layout.preferredWidth: 32 }
        Caption { text: qsTr("%1 of %2 looked up").arg(win.countFinished).arg(win.results.length) }
    }

    component ResultList: ListView {
        id: resultList
        property bool showDetails: false
        clip: true
        spacing: 0
        readonly property real templateWidth: Math.min(264, (width - 12) * 0.44)
        ScrollBar.vertical: ScrollBar {}
        header: GridHeader {
            width: resultList.width - 12
            leading: resultList.showDetails ? qsTr("Item") : qsTr("Barcode")
            middle: resultList.showDetails ? qsTr("Template") : ""
            middleWidth: resultList.templateWidth
            visible: resultList.count > 0
            height: visible ? implicitHeight : 0
        }
        delegate: GridRow {
            id: resultRow
            required property var modelData
            required property int index
            alternate: index % 2 !== 0
            readonly property var matchedBranch: win.branchFor(modelData.record)
            readonly property var options: win.optionsFor(modelData.record)
            width: ListView.view.width - 12
            height: Math.max(resultList.showDetails ? 58 : 42, recordDetails.implicitHeight + 16)
            RowLayout {
                anchors.fill: parent
                spacing: 0
                ColumnLayout {
                    id: recordDetails
                    Layout.fillWidth: true
                    Layout.leftMargin: 12
                    Layout.rightMargin: 12
                    spacing: 3
                    Label {
                        Layout.fillWidth: true
                        text: resultRow.modelData.record.AJ || resultRow.modelData.barcode
                        elide: Text.ElideRight
                        font.bold: true
                    }
                    Caption {
                        Layout.fillWidth: true
                        visible: resultList.showDetails
                        text: resultRow.modelData.error || (resultRow.modelData.done
                            ? qsTr("Barcode %1").arg(resultRow.modelData.barcode)
                            : qsTr("Waiting for lookup…"))
                    }
                    Caption {
                        Layout.fillWidth: true
                        visible: resultList.showDetails && !!resultRow.modelData.record.AUTHOR
                        text: qsTr("Author: %1").arg(resultRow.modelData.record.AUTHOR || "")
                    }
                    Flow {
                        Layout.fillWidth: true
                        Layout.preferredHeight: implicitHeight
                        visible: resultList.showDetails && !!resultRow.modelData.record.AB
                        spacing: 8
                        Label {
                            objectName: "resultHomeLibrary"
                            text: qsTr("Home Library: %1").arg(resultRow.modelData.record.AQ || "—")
                            color: win.selectionColor
                        }
                        Label {
                            objectName: "resultItemType"
                            text: qsTr("Item Type: %1").arg(resultRow.modelData.record.TYPE || "—")
                            color: win.editColor
                        }
                        Label {
                            objectName: "resultShelvingLocation"
                            text: qsTr("Shelving Location: %1").arg(resultRow.modelData.record.LOCATION || "—")
                            color: win.copyColor
                        }
                    }
                    Caption {
                        Layout.fillWidth: true
                        visible: resultList.showDetails && !!resultRow.modelData.record.AB && !resultRow.matchedBranch
                        text: qsTr("Add a branch whose name matches the Home Library code.")
                    }
                    Caption {
                        Layout.fillWidth: true
                        visible: resultList.showDetails && !!resultRow.modelData.record.AB && resultRow.modelData.record.AB !== resultRow.modelData.barcode
                        text: qsTr("Barcode on record in Koha: %1").arg(resultRow.modelData.record.AB || "")
                    }
                }
                GridDivider { visible: resultList.showDetails }
                Item {
                    visible: resultList.showDetails
                    Layout.preferredWidth: resultList.templateWidth
                    Layout.fillHeight: true
                    ComboBox {
                        objectName: visible ? "matchingTemplate" : ""
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.leftMargin: 8
                        anchors.rightMargin: 8
                        visible: resultList.showDetails && !!resultRow.modelData.record.AB
                        enabled: resultRow.options.length > 0
                        model: resultRow.options
                        textRole: "name"
                        valueRole: "id"
                        currentIndex: resultRow.options.findIndex(entry => entry.id === win.selected[resultRow.modelData.barcode])
                        displayText: currentIndex >= 0 ? currentText : count ? qsTr("Select template") : qsTr("No matching templates")
                        Accessible.name: qsTr("Template for %1").arg(resultRow.modelData.record.AJ || resultRow.modelData.barcode)
                        onActivated: win.selectTemplate(resultRow.modelData.barcode, currentValue)
                    }
                }
                GridDivider {}
                ActionIcon {
                    Layout.preferredWidth: 72
                    Layout.fillHeight: true
                    icon.source: "qrc:/icons/trash.svg"
                    icon.color: win.dangerColor
                    Accessible.name: qsTr("Remove barcode %1").arg(resultRow.modelData.barcode)
                    hint: qsTr("Remove item")
                    enabled: !win.batchBusy
                    onClicked: win.removeResult(resultRow.modelData.barcode)
                }
            }
        }
    }

    component LabelPreview: Item {
        property var rendered: ({})
        property real labelWidth: 0
        property real labelHeight: 0
        readonly property real aspect: labelWidth > 0 && labelHeight > 0 ? labelWidth / labelHeight : 0
        implicitWidth: 205
        implicitHeight: 250
        Image {
            objectName: "labelPreviewImage"
            anchors.centerIn: parent
            source: parent.rendered.image || ""
            width: Math.min(parent.width, parent.height * parent.aspect)
            height: parent.aspect > 0 ? width / parent.aspect : 0
            fillMode: Image.Stretch
            cache: false
        }
    }

    component EditorDialog: Dialog {
        anchors.centerIn: Overlay.overlay
        modal: true
        closePolicy: Popup.NoAutoClose
    }

    component TemplateTextField: TextField {}
    component TemplateComboBox: ComboBox {}
    component TemplateSpinBox: SpinBox {}
    component TemplateCheckBox: CheckBox {}

    ColumnLayout {
        anchors.fill: parent
        spacing: 8
        LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
        LayoutMirroring.childrenInherit: true

        RowLayout {
            Layout.fillWidth: true
            spacing: 4
            SegmentButton { objectName: "labelsScan"; text: qsTr("Scan"); checked: win.mode < 2; onClicked: win.goTo(win.mode === 1 ? 1 : 0) }
            SegmentButton { objectName: "labelsTemplates"; text: qsTr("Templates"); checked: win.mode === 2; onClicked: win.goTo(2) }
            SegmentButton { objectName: "labelsBranches"; text: qsTr("Branches"); checked: win.mode === 3; onClicked: win.goTo(3) }
            Item { Layout.fillWidth: true }
            Caption {
                visible: !win.labels.kohaConfigured && win.labels.source === "koha"
                text: qsTr("Koha isn't set up yet.")
                color: win.colors.edit
            }
            Button {
                visible: !win.labels.kohaConfigured && win.labels.source === "koha"
                text: qsTr("Set up Koha…")
                onClicked: win.app.openSettingsPage("koha")
            }
        }

        RowLayout {
            visible: win.mode === 2
            Layout.fillWidth: true
            Label { text: qsTr("Branch") }
            ComboBox {
                id: branchSelect
                objectName: "branchSelect"
                Layout.preferredWidth: 265
                model: win.branches
                textRole: "name"
                valueRole: "id"
                currentIndex: win.branches.findIndex(entry => entry.id === win.branchId)
                displayText: win.branch.name || qsTr("Choose a branch")
                enabled: !win.batchBusy && win.mode !== 1
                onActivated: win.selectBranch(currentValue)
            }
            Item { Layout.fillWidth: true }
            TemplateTextField {
                id: templateSearch
                objectName: "templateSearch"
                Layout.alignment: Qt.AlignVCenter
                Layout.preferredWidth: 300
                placeholderText: qsTr("Search templates")
                Accessible.name: placeholderText
            }
        }

        StackLayout {
            currentIndex: win.mode
            Layout.fillWidth: true
            Layout.fillHeight: true

            Item {
                StackLayout {
                    anchors.fill: parent
                    currentIndex: win.stage
                    Item {
                        RowLayout {
                            anchors.fill: parent
                            spacing: 18
                            Panel {
                                Layout.preferredWidth: 285
                                Layout.fillHeight: true
                                ColumnLayout {
                                    anchors.fill: parent
                                    anchors.margins: 20
                                    Label { text: qsTr("Scan books"); font.pixelSize: 22; font.bold: true }
                                    Caption {
                                        Layout.fillWidth: true
                                        text: qsTr("Scan each barcode or type it and press Enter to add it to the batch.")
                                    }
                                    TextField {
                                        id: barcode
                                        objectName: "barcode"
                                        Layout.fillWidth: true
                                        placeholderText: qsTr("Item barcode")
                                        selectByMouse: true
                                        onAccepted: win.addBarcode()
                                    }
                                    Button {
                                        text: qsTr("Add barcode")
                                        enabled: barcode.text.trim().length > 0
                                        onClicked: win.addBarcode()
                                    }
                                    Caption {
                                        Layout.fillWidth: true
                                        visible: labels.branches.length === 0
                                        text: qsTr("Add branches named for their Koha Home Library codes to use templates.")
                                    }
                                    Button {
                                        visible: labels.branches.length === 0
                                        text: qsTr("Add branch")
                                        onClicked: branchEditor.edit({})
                                    }
                                    Item { Layout.fillHeight: true }
                                }
                            }
                            Panel {
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                ColumnLayout {
                                    anchors.fill: parent
                                    anchors.margins: 20
                                    RowLayout {
                                        Layout.fillWidth: true
                                        Label { text: qsTr("Barcode queue"); font.pixelSize: 22; font.bold: true }
                                        Item { Layout.fillWidth: true }
                                        QueryProgress { visible: win.autoQuery && win.batchBusy }
                                    }
                                    Caption {
                                        Layout.fillWidth: true
                                        text: win.queued.length ? qsTr("%1 barcode(s) in queue.").arg(win.queued.length)
                                                                : qsTr("Scanned barcodes appear here.")
                                    }
                                    ResultList {
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true
                                        showDetails: win.autoQuery
                                        model: showDetails ? win.results
                                            : win.queued.map(value => ({barcode: value, record: {}, error: "", done: false}))
                                    }
                                    RowLayout {
                                        Layout.fillWidth: true
                                        CheckBox {
                                            objectName: "autoQuery"
                                            text: qsTr("Auto-Query")
                                            checked: win.autoQuery
                                            enabled: !win.batchBusy
                                            onToggled: {
                                                win.autoQuery = checked
                                                if (checked)
                                                    win.startQueries(false)
                                                barcode.forceActiveFocus()
                                            }
                                        }
                                        Item { Layout.fillWidth: true }
                                        PrimaryButton {
                                            objectName: "submitBatch"
                                            text: qsTr("Submit to Koha")
                                            visible: !win.autoQuery
                                            enabled: !win.batchBusy && (win.queued.length > 0 || barcode.text.trim().length > 0)
                                            onClicked: win.submit()
                                        }
                                        PrimaryButton {
                                            objectName: "reviewAutoBatch"
                                            text: qsTr("Review labels")
                                            visible: win.autoQuery
                                            enabled: win.canReview
                                            onClicked: win.prepareReview()
                                        }
                                    }
                                }
                            }
                        }
                    }
                    Item {
                        Panel {
                            anchors.fill: parent
                            ColumnLayout {
                                anchors.fill: parent
                                anchors.margins: 20
                                RowLayout {
                                    Layout.fillWidth: true
                                    Label { text: qsTr("Choose templates"); font.pixelSize: 22; font.bold: true }
                                    Item { Layout.fillWidth: true }
                                    QueryProgress { visible: win.batchBusy }
                                }
                                ResultList {
                                    Layout.fillWidth: true
                                    Layout.fillHeight: true
                                    showDetails: true
                                    model: win.results
                                }
                                RowLayout {
                                    Layout.fillWidth: true
                                    Button { text: qsTr("Back to barcodes"); enabled: !win.batchBusy; onClicked: { win.stage = 0; barcode.forceActiveFocus() } }
                                    Item { Layout.fillWidth: true }
                                    PrimaryButton {
                                        objectName: "reviewBatch"
                                        text: qsTr("Review labels")
                                        enabled: win.canReview
                                        onClicked: win.prepareReview()
                                    }
                                }
                            }
                        }
                    }
                }
            }

            Item {
                id: confirmation
                function printLabels() {
                    return labels.printBatch(win.reviewJobs)
                }
                ColumnLayout {
                    anchors.fill: parent
                    spacing: 12
                    RowLayout {
                        Layout.fillWidth: true
                        Label { text: qsTr("Review labels"); font.pixelSize: 22; font.bold: true }
                        Item { Layout.fillWidth: true }
                        Caption { text: qsTr("%1 label(s)").arg(win.reviewJobs.length) }
                    }
                    ScrollView {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        contentWidth: availableWidth
                        clip: true
                        ColumnLayout {
                            width: parent.width
                            spacing: 12
                            Repeater {
                                model: win.reviewJobs
                                delegate: Panel {
                                    id: jobCard
                                    required property var modelData
                                    required property int index
                                    property var previewLines: modelData.lines
                                    readonly property var rendered: labels.preview(modelData.label, previewLines, false, win.usePrinterMargins)
                                    Layout.fillWidth: true
                                    implicitHeight: Math.max(288, jobContents.implicitHeight + 32)
                                    RowLayout {
                                        id: jobContents
                                        anchors.fill: parent
                                        anchors.margins: 16
                                        spacing: 18
                                        ColumnLayout {
                                            Layout.fillWidth: true
                                            Layout.alignment: Qt.AlignTop
                                            Label {
                                                Layout.fillWidth: true
                                                text: jobCard.modelData.title
                                                wrapMode: Text.Wrap
                                                font.bold: true
                                            }
                                            Caption {
                                                Layout.fillWidth: true
                                                text: qsTr("%1 · %2").arg(jobCard.modelData.barcode).arg(jobCard.modelData.label.name)
                                            }
                                            Repeater {
                                                model: jobCard.modelData.lines
                                                delegate: ColumnLayout {
                                                    id: lineEditor
                                                    required property var modelData
                                                    required property int index
                                                    Layout.fillWidth: true
                                                    Label { text: lineEditor.modelData.code ? win.fieldName(lineEditor.modelData.code) : qsTr("Fixed text") }
                                                    Caption {
                                                        Layout.fillWidth: true
                                                        visible: lineEditor.modelData.missing && editedText.text.trim().length === 0
                                                        text: qsTr("Koha did not return this field. You can enter it here.")
                                                    }
                                                    TextArea {
                                                        id: editedText
                                                        objectName: lineEditor.modelData.missing ? "reviewMissingText" : "reviewText"
                                                        Layout.fillWidth: true
                                                        Layout.minimumHeight: implicitHeight
                                                        topPadding: 4
                                                        bottomPadding: 4
                                                        text: lineEditor.modelData.text
                                                        placeholderText: qsTr("Text to print")
                                                        palette.base: win.backgroundColor
                                                        Accessible.name: lineEditor.modelData.code ? win.fieldName(lineEditor.modelData.code) : qsTr("Fixed text")
                                                        wrapMode: TextEdit.Wrap
                                                        selectByMouse: true
                                                        onTextChanged: if (text !== lineEditor.modelData.text) {
                                                            const job = win.reviewJobs[jobCard.index]
                                                            job.lines[lineEditor.index].text = text
                                                            jobCard.previewLines = job.lines.slice()
                                                        }
                                                    }
                                                }
                                            }
                                            Caption {
                                                Layout.fillWidth: true
                                                visible: jobCard.rendered.missingFonts.length > 0
                                                text: qsTr("Using substitute fonts for: %1").arg(jobCard.rendered.missingFonts.join(", "))
                                            }
                                            Caption {
                                                Layout.fillWidth: true
                                                text: qsTr("Text exceeds the label. Shorten it or adjust the template.")
                                                visible: !jobCard.rendered.fits
                                                color: win.dangerColor
                                            }
                                        }
                                        ColumnLayout {
                                            Layout.fillWidth: false
                                            Layout.preferredWidth: 280
                                            Layout.alignment: Qt.AlignTop
                                            Caption {
                                                text: win.dimensionsText(jobCard.modelData.label.width, jobCard.modelData.label.height)
                                            }
                                            LabelPreview {
                                                Layout.fillWidth: true
                                                Layout.preferredHeight: 225
                                                rendered: jobCard.rendered
                                                labelWidth: jobCard.modelData.label.width
                                                labelHeight: jobCard.modelData.label.height
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        Button { text: win.autoQuery ? qsTr("Back to scan") : qsTr("Back to templates"); onClicked: win.goTo(0) }
                        Button { text: qsTr("New batch"); onClicked: newBatchDialog.open() }
                        Item { Layout.fillWidth: true }
                        PrimaryButton { text: qsTr("Print batch"); onClicked: confirmation.printLabels() }
                    }
                }
            }

            Item {
                Panel {
                    anchors.fill: parent
                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 20
                        RowLayout {
                            Layout.fillWidth: true
                            Label { text: qsTr("Templates"); font.pixelSize: 22; font.bold: true }
                            Item { Layout.fillWidth: true }
                            PrimaryButton { objectName: "newTemplate"; text: qsTr("New template"); enabled: !!win.branchId; onClicked: editor.edit(labels.newTemplate()) }
                        }
                        Caption {
                            objectName: "templateInstructions"
                            Layout.fillWidth: true
                            text: qsTr("Create Multiple Templates, Set matching rules per template so only relevant templates appear")
                        }
                        Caption {
                            visible: win.templates.length === 0
                            Layout.fillWidth: true
                            text: win.branchId ? qsTr("Create a template for this branch.") : qsTr("Add a branch before creating templates.")
                        }
                        Caption {
                            visible: win.templates.length > 0 && templateGrid.count === 0
                            Layout.fillWidth: true
                            text: qsTr("No templates match your search.")
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            spacing: 12
                            ListView {
                                id: templateGrid
                                objectName: "templateGrid"
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                property string previewTemplateId: ""
                                readonly property var previewTemplate: (model || []).find(label => label.id === previewTemplateId)
                                                                            || (model || [])[0] || ({})
                                readonly property real ruleWidth: Math.min(340, (width - 12) * 0.40)
                                clip: true
                                headerPositioning: ListView.OverlayHeader
                                model: {
                                    const query = templateSearch.text.trim().toLocaleLowerCase()
                                    return query ? win.templates.filter(label => label.name.toLocaleLowerCase().includes(query))
                                                 : win.templates
                                }
                                header: GridHeader {
                                    width: templateGrid.width - 12
                                    z: 2
                                    leading: qsTr("Template")
                                    middle: qsTr("Matching rule")
                                    middleWidth: templateGrid.ruleWidth
                                    actionWidth: 144
                                    visible: templateGrid.count > 0
                                    height: visible ? implicitHeight : 0
                                }
                                delegate: GridRow {
                                    id: templateRow
                                    required property var modelData
                                    required property int index
                                    width: ListView.view.width - 12
                                    height: Math.max(54, ruleCell.implicitHeight + 20)
                                    alternate: index % 2 !== 0
                                    border.color: modelData.id === templateGrid.previewTemplate.id ? win.selectionColor : win.gridColor
                                    RowLayout {
                                        anchors.fill: parent
                                        spacing: 0
                                        ItemDelegate {
                                            id: previewChoice
                                            objectName: "chooseTemplatePreview"
                                            Layout.fillWidth: true
                                            Layout.fillHeight: true
                                            Layout.minimumWidth: 0
                                            padding: 0
                                            topInset: 1
                                            bottomInset: 1
                                            leftInset: 1
                                            text: templateRow.modelData.name
                                            Accessible.description: win.ruleSummary(templateRow.modelData)
                                            onClicked: templateGrid.previewTemplateId = templateRow.modelData.id
                                            background: Rectangle {
                                                color: previewChoice.hovered || previewChoice.activeFocus
                                                    ? win.activeColor : "transparent"
                                            }
                                            contentItem: RowLayout {
                                                spacing: 0
                                                Label {
                                                    objectName: "templateNameCell"
                                                    Layout.fillWidth: true
                                                    Layout.minimumWidth: 0
                                                    Layout.leftMargin: 12
                                                    Layout.rightMargin: 12
                                                    text: previewChoice.text
                                                    elide: Text.ElideRight
                                                    verticalAlignment: Text.AlignVCenter
                                                    font.bold: true
                                                }
                                                GridDivider {}
                                                Label {
                                                    id: ruleCell
                                                    objectName: "templateRuleCell"
                                                    Layout.preferredWidth: templateGrid.ruleWidth - 24
                                                    Layout.minimumWidth: Layout.preferredWidth
                                                    Layout.maximumWidth: Layout.preferredWidth
                                                    Layout.leftMargin: 12
                                                    Layout.rightMargin: 12
                                                    color: win.secondaryColor
                                                    textFormat: Text.StyledText
                                                    wrapMode: Text.Wrap
                                                    text: win.ruleSummary(templateRow.modelData, true)
                                                    Accessible.name: win.ruleSummary(templateRow.modelData)
                                                }
                                            }
                                        }
                                        GridDivider {}
                                        ActionIcon {
                                            objectName: "editTemplateIcon"
                                            Layout.preferredWidth: 48
                                            Layout.fillHeight: true
                                            icon.source: "qrc:/icons/pencil.svg"
                                            icon.color: win.editColor
                                            Accessible.name: qsTr("Edit template %1").arg(templateRow.modelData.name)
                                            hint: qsTr("Edit template")
                                            onClicked: editor.edit(templateRow.modelData)
                                        }
                                        GridDivider {}
                                        ActionIcon {
                                            objectName: "cloneTemplateIcon"
                                            Layout.preferredWidth: 47
                                            Layout.fillHeight: true
                                            icon.source: "qrc:/icons/copy.svg"
                                            icon.color: win.copyColor
                                            Accessible.name: qsTr("Clone template %1").arg(templateRow.modelData.name)
                                            hint: qsTr("Clone template")
                                            onClicked: { cloneDialog.label = templateRow.modelData; cloneDialog.open() }
                                        }
                                        GridDivider {}
                                        ActionIcon {
                                            objectName: "deleteTemplateIcon"
                                            Layout.preferredWidth: 47
                                            Layout.fillHeight: true
                                            icon.source: "qrc:/icons/trash.svg"
                                            icon.color: win.dangerColor
                                            Accessible.name: qsTr("Delete template %1").arg(templateRow.modelData.name)
                                            hint: qsTr("Delete template")
                                            onClicked: { deleteDialog.label = templateRow.modelData; deleteDialog.open() }
                                        }
                                    }
                                }
                                ScrollBar.vertical: ScrollBar {}
                            }
                            Panel {
                                id: templatePreviewPane
                                objectName: "templatePreviewPane"
                                Layout.preferredWidth: 190
                                Layout.fillHeight: true
                                visible: templateGrid.count > 0
                                readonly property var label: templateGrid.previewTemplate
                                readonly property var sampleLines: label.id ? labels.resolve(label, win.fictionalLabelRecord) : []
                                readonly property var rendering: label.id && win.colors.background
                                    ? labels.preview(label, sampleLines, true, win.usePrinterMargins) : ({})
                                ColumnLayout {
                                    anchors.fill: parent
                                    anchors.margins: 12
                                    Label { text: qsTr("Label preview"); font.bold: true }
                                    Caption {
                                        Layout.fillWidth: true
                                        text: templatePreviewPane.label.name || ""
                                    }
                                    Caption { text: qsTr("Sample item") }
                                    LabelPreview {
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true
                                        Layout.minimumWidth: 0
                                        rendered: templatePreviewPane.rendering
                                        labelWidth: templatePreviewPane.label.width || 0
                                        labelHeight: templatePreviewPane.label.height || 0
                                    }
                                    Caption {
                                        Layout.fillWidth: true
                                        visible: !!templatePreviewPane.label.id && !templatePreviewPane.rendering.fits
                                        text: qsTr("Sample text does not fit.")
                                    }
                                    ListView {
                                        objectName: "templatePreviewLegend"
                                        Layout.fillWidth: true
                                        Layout.preferredHeight: Math.min(contentHeight, 145)
                                        Accessible.name: qsTr("Label lines")
                                        clip: true
                                        spacing: 6
                                        model: templatePreviewPane.sampleLines
                                        ScrollBar.vertical: ScrollBar {}
                                        delegate: RowLayout {
                                            id: legendLine
                                            required property var modelData
                                            required property int index
                                            width: ListView.view.width - 12
                                            Rectangle {
                                                Layout.preferredWidth: 9
                                                Layout.preferredHeight: 9
                                                Layout.alignment: Qt.AlignTop
                                                Layout.topMargin: 4
                                                radius: 2
                                                color: win.fieldColor(legendLine.modelData.colorIndex ?? legendLine.index)
                                                border.color: win.colors.outline
                                            }
                                            ColumnLayout {
                                                Layout.fillWidth: true
                                                spacing: 0
                                                Label {
                                                    Layout.fillWidth: true
                                                    text: legendLine.modelData.code ? win.fieldName(legendLine.modelData.code) : qsTr("Fixed text")
                                                    textFormat: Text.PlainText
                                                    elide: Text.ElideRight
                                                }
                                                Caption {
                                                    Layout.fillWidth: true
                                                    text: legendLine.modelData.text.replace(/\s+/g, " ").trim() || qsTr("No sample value")
                                                    textFormat: Text.PlainText
                                                    elide: Text.ElideRight
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }

            Item {
                Panel {
                    anchors.fill: parent
                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 20
                        RowLayout {
                            Layout.fillWidth: true
                            Label { text: qsTr("Branches"); font.pixelSize: 22; font.bold: true }
                            Item { Layout.fillWidth: true }
                            PrimaryButton { text: qsTr("Add branch"); onClicked: branchEditor.edit({}) }
                        }
                        Caption { Layout.fillWidth: true; text: qsTr("Each branch has its own templates. All branches use the shared Koha connection.") }
                        ListView {
                            id: branchGrid
                            objectName: "branchGrid"
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            clip: true
                            headerPositioning: ListView.OverlayHeader
                            model: win.branches
                            header: GridHeader {
                                width: branchGrid.width - 12
                                z: 2
                                leading: qsTr("Branch")
                                actionWidth: 112
                                visible: branchGrid.count > 0
                                height: visible ? implicitHeight : 0
                            }
                            delegate: BranchTableRow {
                                required property var modelData
                                required property int index
                                width: ListView.view.width - 12
                                alternate: index % 2 !== 0
                                branchName: modelData.name
                                onRename: branchEditor.edit(modelData)
                                onRemove: {
                                    deleteBranchDialog.branch = modelData
                                    deleteBranchDialog.open()
                                }
                            }
                            ScrollBar.vertical: ScrollBar {}
                        }
                    }
                }
            }
        }
        Caption { Layout.fillWidth: true; text: win.batchNote || (win.batchBusy ? "" : labels.status); visible: text.length > 0 }
    }


    readonly property bool inches: labels.printSettings.unit !== "mm"
    readonly property bool usePrinterMargins: labels.printSettings.usePrinterMargins

    function dimensionText(mm, useInches) {
        return String(Number((useInches ? mm / 25.4 : mm).toFixed(10)))
    }

    function dimensionsText(width, height) {
        const format = inches ? qsTr("%1 × %2 in") : qsTr("%1 × %2 mm")
        return format.arg(dimensionText(width, inches)).arg(dimensionText(height, inches))
    }

    function templateRules(label) {
        if (label.matchRules)
            return label.matchRules
        return label.matchCode ? [{code: label.matchCode, value: label.matchValue || ""}] : []
    }

    function escapeStyledText(text) {
        return text.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;")
    }

    function ruleSummary(label, highlightOperators) {
        const rules = templateRules(label).map(rule => qsTr("%1 matches %2").arg(fieldName(rule.code)).arg(rule.value))
        if (!rules.length)
            return qsTr("Available for all items")
        const separator = label.matchMode === "and" ? qsTr(" and ") : qsTr(" or ")
        if (!highlightOperators)
            return rules.join(separator)
        const operatorText = escapeStyledText(separator.trim().toUpperCase())
        const styledSeparator = ' <font color="' + ruleOperatorColor + '"><b>' + operatorText + '</b></font><br>'
        return rules.map(escapeStyledText).join(styledSeparator)
    }

    function fieldKey(text) {
        const key = text.trim()
        return key.includes(".") ? key : key.toUpperCase()
    }

    function fieldName(code) {
        switch (code) {
        case "AB": return qsTr("Barcode (AB)")
        case "AJ": return qsTr("Title (AJ)")
        case "AQ": return qsTr("Home Library (AQ)")
        case "AP": return qsTr("Current location (AP)")
        case "BG": return qsTr("Owner (BG)")
        case "CR": return qsTr("Collection (CR)")
        case "CK": return qsTr("Media type (CK)")
        case "CS": return qsTr("Call number (CS)")
        case "LOCATION": return qsTr("Shelving location")
        case "TYPE": return qsTr("Item type")
        case "AUTHOR": return qsTr("Author")
        case "AUTHOR.last": return qsTr("Author last name")
        case "AUTHOR.first": return qsTr("Author first name")
        case "AUTHOR.initial": return qsTr("Author first initial")
        case "AUTHOR.cutter": return qsTr("Author cutter (3 letters)")
        case "SUBJECT": return qsTr("Biography subject")
        case "SUBJECT.last": return qsTr("Subject last name")
        case "SUBJECT.cutter": return qsTr("Subject cutter (3 letters)")
        case "TITLE.first": return qsTr("First word of title")
        case "SERIES": return qsTr("Series title")
        case "SERIES.volume": return qsTr("Series volume")
        case "YEAR": return qsTr("Publication year")
        case "COPY": return qsTr("Copy number")
        case "ISSUE": return qsTr("Serial issue")
        case "AR.level": return qsTr("Accelerated Reader level")
        case "AR.points": return qsTr("Accelerated Reader points")
        default: return code
        }
    }

    EditorDialog {
        id: branchEditor
        title: branchKey ? qsTr("Rename branch") : qsTr("Add branch")
        width: 430
        property string branchKey: ""
        function edit(entry) {
            branchKey = entry.id || ""
            branchName.text = entry.name || ""
            open()
            branchName.forceActiveFocus()
        }
        function save() {
            if (labels.saveBranch({id: branchKey, name: branchName.text})) {
                if (!win.branchId)
                    win.selectBranch(win.branches[0].id)
                close()
            }
        }
        contentItem: ColumnLayout {
            Label { text: qsTr("Branch name") }
            TextField {
                id: branchName
                Layout.fillWidth: true
                Accessible.name: qsTr("Branch name")
                onAccepted: branchEditor.save()
            }
            Caption { Layout.fillWidth: true; text: labels.status }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                Button { text: qsTr("Cancel"); onClicked: branchEditor.close() }
                Button { text: qsTr("Save branch"); onClicked: branchEditor.save() }
            }
        }
    }


    Dialog {
        id: exportBranchPicker
        objectName: "exportBranchPicker"
        title: qsTr("Choose branches to export")
        width: 430
        focus: true
        modal: true
        anchors.centerIn: Overlay.overlay
        property var selected: []
        function selectAll() {
            selected = win.branches.map(branch => branch.id)
        }
        function choose() {
            selectAll()
            open()
        }
        function select(id, checked) {
            if (checked && !selected.includes(id))
                selected = selected.concat([id])
            else if (!checked)
                selected = selected.filter(entry => entry !== id)
        }
        contentItem: ColumnLayout {
            RowLayout {
                Layout.fillWidth: true
                Button { text: qsTr("Select all"); onClicked: exportBranchPicker.selectAll() }
                Button {
                    objectName: "clearExportBranches"
                    text: qsTr("Clear selection")
                    onClicked: exportBranchPicker.selected = []
                }
            }
            ListView {
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(280, contentHeight)
                model: win.branches
                clip: true
                ScrollBar.vertical: ScrollBar {}
                delegate: CheckBox {
                    required property var modelData
                    objectName: "exportBranchCheckbox"
                    width: ListView.view.width
                    text: modelData.name
                    checked: exportBranchPicker.selected.includes(modelData.id)
                    onToggled: exportBranchPicker.select(modelData.id, checked)
                }
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                Button { text: qsTr("Cancel"); onClicked: exportBranchPicker.close() }
                Button {
                    objectName: "saveSelectedBranches"
                    text: qsTr("Export selected…")
                    enabled: exportBranchPicker.selected.length > 0
                    onClicked: {
                        exportBranchPicker.close()
                        exportConfigDialog.open()
                    }
                }
            }
        }
    }

    component ImportLabelComparison: ColumnLayout {
        id: comparison
        required property var label
        required property var sample
        required property string heading
        readonly property var rendering: label.width ? labels.preview(label, labels.resolve(label, sample), false, win.usePrinterMargins) : ({})
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.minimumWidth: 0
        Label { text: comparison.heading; font.bold: true }
        Caption {
            Layout.fillWidth: true
            text: comparison.label.width ? win.dimensionsText(comparison.label.width, comparison.label.height) : ""
        }
        Caption {
            Layout.fillWidth: true
            visible: !!comparison.label.width
            text: win.ruleSummary(comparison.label)
        }
        LabelPreview {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.preferredHeight: 130
            rendered: comparison.rendering
            labelWidth: comparison.label.width || 0
            labelHeight: comparison.label.height || 0
        }
        Caption {
            Layout.fillWidth: true
            visible: !!comparison.label.width && !comparison.rendering.fits
            text: qsTr("Sample text does not fit.")
        }
    }

    EditorDialog {
        id: importReview
        objectName: "importReview"
        title: qsTr("Review template import")
        width: Math.min(win.width - 48, 820)
        height: Math.min(win.height - 48, rows.length ? 650 : 300)
        property var rows: []
        property int activeRow: -1
        property int branchCount: 0
        property bool addsBranches: false
        property var skippedTitleWords: undefined
        property string error: ""
        readonly property var selected: rows[activeRow] || ({})
        readonly property var sample: sampleFor(selected)
        readonly property var actions: [
            {code: "import", label: qsTr("Import")},
            {code: "skip", label: qsTr("Skip")},
            {code: "overwrite", label: qsTr("Overwrite")},
            {code: "rename", label: qsTr("Rename")}
        ]

        function sampleFor(row) {
            const record = Object.assign({}, win.fictionalLabelRecord)
            const labels = [row.comparison, row.incoming]
            for (const label of labels) {
                if (!label || !label.lines)
                    continue
                for (const line of label.lines) {
                    if (line.code && record[line.code] === undefined)
                        record[line.code] = qsTr("Example")
                }
            }
            return record
        }

        function review(url) {
            const result = labels.reviewBranchImport(url)
            if (!result.rows)
                return
            rows = result.rows
            branchCount = result.branchCount
            addsBranches = result.addsBranches
            skippedTitleWords = result.skippedTitleWords
            importSkippedWords.checked = false
            error = ""
            choices.clear()
            for (const row of rows) {
                choices.append({branchName: row.branchName, templateName: row.templateName,
                    duplicate: row.duplicate, canOverwrite: row.canOverwrite,
                    action: row.defaultAction, rename: ""})
            }
            const firstDuplicate = rows.findIndex(row => row.duplicate)
            activeRow = firstDuplicate >= 0 ? firstDuplicate : rows.length ? 0 : -1
            open()
            if (activeRow >= 0)
                templateImportList.positionViewAtIndex(activeRow, ListView.Contain)
        }

        function apply() {
            const decisions = []
            for (let i = 0; i < choices.count; ++i) {
                const row = choices.get(i)
                decisions.push({action: row.action, name: row.rename})
            }
            if (!labels.applyBranchImport(decisions, importSkippedWords.checked)) {
                error = labels.status
                return
            }
            if (!win.branchId && win.branches.length)
                win.selectBranch(win.branches[0].id)
            close()
        }

        onClosed: {
            labels.cancelBranchImport()
            rows = []
            choices.clear()
            activeRow = -1
        }
        ListModel { id: choices }
        contentItem: ColumnLayout {
            spacing: 10
            Caption {
                Layout.fillWidth: true
                visible: choices.count > 0 || importReview.addsBranches
                text: qsTr("%1 branch(es), %2 template(s) to review. Unchanged duplicates are skipped. Select a template to compare.")
                    .arg(importReview.branchCount).arg(choices.count)
            }
            CheckBox {
                id: importSkippedWords
                objectName: "importSkippedTitleWords"
                visible: importReview.skippedTitleWords !== undefined
                text: qsTr("Import skipped title words")
            }
            Caption {
                Layout.fillWidth: true
                visible: importSkippedWords.visible
                text: qsTr("Replaces the current skipped-word list with the one from this file.")
            }
            Caption {
                Layout.fillWidth: true
                visible: importSkippedWords.visible
                maximumLineCount: 2
                elide: Text.ElideRight
                textFormat: Text.PlainText
                text: importReview.skippedTitleWords === undefined ? ""
                    : importReview.skippedTitleWords.join(", ") || qsTr("No skipped words")
            }
            ListView {
                id: templateImportList
                objectName: "templateImportList"
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumHeight: 78
                visible: choices.count > 0
                clip: true
                model: choices
                ScrollBar.vertical: ScrollBar {}
                delegate: RowLayout {
                    id: importRow
                    required property int index
                    required property string branchName
                    required property string templateName
                    required property bool duplicate
                    required property bool canOverwrite
                    required property string action
                    required property string rename
                    width: ListView.view.width - 12
                    readonly property var actionOptions: importReview.actions.filter(option => {
                        if (option.code === "overwrite")
                            return canOverwrite
                        if (option.code === "rename")
                            return duplicate
                        return option.code === "skip" || !duplicate
                    })
                    Button {
                        Layout.fillWidth: true
                        checked: importReview.activeRow === importRow.index
                        text: qsTr("%1 — %2").arg(importRow.branchName).arg(importRow.templateName)
                        onClicked: importReview.activeRow = importRow.index
                        contentItem: Label {
                            text: parent.text
                            elide: Text.ElideRight
                            verticalAlignment: Text.AlignVCenter
                        }
                    }
                    ComboBox {
                        objectName: "importTemplateAction"
                        Layout.preferredWidth: 130
                        model: importRow.actionOptions
                        textRole: "label"
                        valueRole: "code"
                        currentIndex: importRow.actionOptions.findIndex(option => option.code === importRow.action)
                        Accessible.name: qsTr("Import action for %1").arg(importRow.templateName)
                        onActivated: {
                            importReview.activeRow = importRow.index
                            choices.setProperty(importRow.index, "action", currentValue)
                        }
                    }
                    TemplateTextField {
                        objectName: "importTemplateName"
                        Layout.preferredWidth: 185
                        visible: importRow.action === "rename"
                        text: importRow.rename
                        placeholderText: qsTr("New template name")
                        Accessible.name: placeholderText
                        onTextEdited: choices.setProperty(importRow.index, "rename", text)
                    }
                }
            }
            Caption {
                Layout.fillWidth: true
                visible: importReview.activeRow >= 0
                text: qsTr("The previews use the same fictional item.")
            }
            Caption {
                Layout.fillWidth: true
                visible: !!importReview.selected.duplicate && !importReview.selected.canOverwrite
                text: qsTr("Several existing templates have this name. Skip or rename the incoming template.")
            }
            RowLayout {
                Layout.fillWidth: true
                Layout.preferredHeight: 230
                visible: importReview.activeRow >= 0
                spacing: 20
                ImportLabelComparison {
                    objectName: "existingImportPreview"
                    visible: !!importReview.selected.duplicate
                    heading: importReview.selected.existing ? qsTr("Existing template") : qsTr("Earlier in this file")
                    label: importReview.selected.comparison || ({})
                    sample: importReview.sample
                }
                ImportLabelComparison {
                    objectName: "incomingImportPreview"
                    heading: qsTr("Incoming template")
                    label: importReview.selected.incoming || ({})
                    sample: importReview.sample
                }
            }
            Caption { Layout.fillWidth: true; visible: text.length > 0; text: importReview.error }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                Button { text: qsTr("Cancel"); onClicked: importReview.close() }
                PrimaryButton {
                    objectName: "applyTemplateImport"
                    text: qsTr("Import selected")
                    enabled: choices.count > 0 || importReview.addsBranches || importSkippedWords.checked
                    onClicked: importReview.apply()
                }
            }
        }
    }

    FileDialog {
        id: exportConfigDialog
        title: qsTr("Export branches and templates")
        fileMode: FileDialog.SaveFile
        defaultSuffix: "json"
        nameFilters: [qsTr("Spine label templates (*.json)")]
        onAccepted: labels.exportBranchConfig(selectedFile, exportBranchPicker.selected)
    }

    FileDialog {
        id: importConfigDialog
        title: qsTr("Import branches and templates")
        fileMode: FileDialog.OpenFile
        nameFilters: [qsTr("Spine label templates (*.json)")]
        onAccepted: importReview.review(selectedFile)
    }

    EditorDialog {
        id: editor
        objectName: "templateEditor"
        width: Math.min(win.width - 36, 1010)
        height: win.height - 42
        title: draftId ? qsTr("Edit template") : qsTr("New template")
        property string draftId: ""
        property var sampleLines: []
        property var ruleDraft: []
        property string ruleMode: "or"
        readonly property var ruleFields: [
            { label: qsTr("Select a field"), code: "" },
            { label: qsTr("Item Type"), code: "TYPE" },
            { label: qsTr("Shelving Location"), code: "LOCATION" },
            { label: qsTr("Collection Code"), code: "CR" },
            { label: qsTr("Custom Koha field"), code: "custom" }
        ]

        function addRule(code, value) {
            const builtIn = ruleFields.some(field => field.code === code)
            matchRows.append({fieldCode: builtIn ? code : "custom", customCode: builtIn ? "" : code,
                              ruleValue: value})
            refreshRules()
        }

        function refreshRules() {
            const rules = []
            for (let i = 0; i < matchRows.count; ++i) {
                const row = matchRows.get(i)
                if (row.fieldCode)
                    rules.push({code: row.fieldCode === "custom" ? win.fieldKey(row.customCode) : row.fieldCode,
                                value: row.ruleValue.trim()})
            }
            ruleDraft = rules
        }

        function changeRule(index, key, value) {
            matchRows.setProperty(index, key, value)
            refreshRules()
        }

        readonly property var sampleRecord: Object.keys(labels.item).length ? labels.item : win.fictionalLabelRecord
        readonly property var labelDraft: {
            const first = ruleDraft[0] || ({code: "", value: ""})
            const label = {id: draftId, name: templateName.text.trim(),
                width: Number(labelWidth.text) * (win.inches ? 25.4 : 1),
                height: Number(labelHeight.text) * (win.inches ? 25.4 : 1),
                centered: centered.checked, matchCode: first.code, matchValue: first.value, lines: sampleLines}
            if (ruleDraft.length > 1 || ruleMode === "and" || (ruleDraft.length && !first.code)) {
                label.matchRules = ruleDraft
                label.matchMode = ruleMode
            }
            return label
        }
        readonly property var rendered: win.colors.background && labels.preview(labelDraft, labels.resolve(labelDraft, sampleRecord), true, win.usePrinterMargins)
        readonly property var trimModes: ["", "firstChars", "lastChars", "beforeNth", "afterNth", "beforeLast", "afterLast"]
        readonly property var choices: ["", "CS", "AB", "AJ", "AUTHOR", "AUTHOR.last", "AUTHOR.first", "AUTHOR.initial",
            "AUTHOR.cutter", "SUBJECT", "SUBJECT.last", "SUBJECT.cutter", "TITLE.first", "SERIES", "SERIES.volume", "YEAR",
            "LOCATION", "CR", "TYPE", "COPY", "ISSUE", "AR.level", "AR.points", "BG", "CK"]
        function edit(label) {
            draftId = label.id
            templateName.text = label.name
            labelWidth.text = win.dimensionText(label.width, win.inches)
            labelHeight.text = win.dimensionText(label.height, win.inches)
            centered.checked = label.centered
            ruleMode = label.matchMode === "and" ? "and" : "or"
            matchRows.clear()
            const savedRules = win.templateRules(label)
            for (const rule of savedRules)
                addRule(rule.code, rule.value)
            if (savedRules.length === 0)
                addRule("", "")
            builderRows.clear()
            const defaultFont = labels.newTemplate().lines[0].font
            for (const line of label.lines) {
                const entry = Object.assign({colorIndex: builderRows.count, code: "", value: "", font: defaultFont, bold: false, split: false,
                    prefix: "", suffix: false, uppercase: false, trimMode: "", trimCount: 3,
                    trimOccurrence: 1, trimDelimiter: "", sameLine: false}, line)
                if (entry.trimMode === "beforeFirst" || entry.trimMode === "afterFirst") {
                    entry.trimMode = entry.trimMode === "beforeFirst" ? "beforeNth" : "afterNth"
                    entry.trimOccurrence = 1
                }
                builderRows.append(entry)
            }
            refresh()
            open()
            templateName.forceActiveFocus()
        }
        function refresh() {
            const collected = []
            for (let i = 0; i < builderRows.count; ++i) {
                const line = builderRows.get(i)
                const entry = {colorIndex: line.colorIndex, code: line.code, value: line.value, points: line.points, font: line.font,
                               bold: line.bold, split: line.split, prefix: line.prefix, suffix: line.suffix, uppercase: line.uppercase,
                               trimMode: line.trimMode, trimCount: line.trimCount, trimOccurrence: line.trimOccurrence, trimDelimiter: line.trimDelimiter}
                if (i > 0 && line.sameLine)
                    entry.sameLine = true
                collected.push(entry)
            }
            sampleLines = collected
        }
        function update(index, key, value) {
            if (index < builderRows.count && builderRows.get(index)[key] !== value) {
                builderRows.setProperty(index, key, value)
                refresh()
            }
        }
        function addLine() {
            const counts = Array(win.colors.fields.length).fill(0)
            for (let i = 0; i < builderRows.count; ++i)
                ++counts[builderRows.get(i).colorIndex % counts.length]
            const colorIndex = counts.indexOf(Math.min(...counts))
            builderRows.append({colorIndex: colorIndex, code: "", value: "", font: labels.newTemplate().lines[0].font, points: 10, bold: false, split: false, prefix: "", suffix: false, uppercase: false, trimMode: "", trimCount: 3, trimOccurrence: 1, trimDelimiter: "", sameLine: false})
            refresh()
            fields.positionViewAtEnd()
        }
        ListModel { id: builderRows }
        ListModel { id: matchRows }
        contentItem: ColumnLayout {
            spacing: 10
            RowLayout {
                Layout.fillWidth: true
                Label { text: qsTr("Template name") }
                TemplateTextField { id: templateName; objectName: "templateName"; Layout.fillWidth: true; Accessible.name: qsTr("Template name") }
                Label { text: (win.inches ? qsTr("Width (in)") : qsTr("Width (mm)")) }
                TemplateTextField { id: labelWidth; Layout.preferredWidth: 92; Accessible.name: (win.inches ? qsTr("Width (in)") : qsTr("Width (mm)")); inputMethodHints: Qt.ImhFormattedNumbersOnly }
                Label { text: (win.inches ? qsTr("Height (in)") : qsTr("Height (mm)")) }
                TemplateTextField { id: labelHeight; Layout.preferredWidth: 92; Accessible.name: (win.inches ? qsTr("Height (in)") : qsTr("Height (mm)")); inputMethodHints: Qt.ImhFormattedNumbersOnly }
                TemplateCheckBox { id: centered; text: qsTr("Center text") }
            }
            Panel {
                objectName: "matchingRulesPanel"
                Layout.fillWidth: true
                implicitHeight: ruleLayout.implicitHeight + 24
                border.color: win.colors.outline
                ColumnLayout {
                    id: ruleLayout
                    anchors.fill: parent
                    anchors.margins: 12
                    RowLayout {
                        Layout.fillWidth: true
                        Label { text: qsTr("Matching rules"); font.bold: true }
                        TemplateComboBox {
                            id: matchMode
                            objectName: "matchRuleMode"
                            Layout.minimumWidth: Math.max(152, implicitWidth)
                            implicitContentWidthPolicy: ComboBox.WidestText
                            Accessible.name: qsTr("Matching rules")
                            textRole: "label"
                            valueRole: "code"
                            model: [{label: qsTr("Match any (OR)"), code: "or"},
                                    {label: qsTr("Match all (AND)"), code: "and"}]
                            currentIndex: editor.ruleMode === "and" ? 1 : 0
                            onActivated: editor.ruleMode = currentValue
                        }
                        Item { Layout.fillWidth: true }
                        Button {
                            objectName: "addMatchRule"
                            text: qsTr("Add rule")
                            onClicked: {
                                editor.addRule("", "")
                                matchRuleList.positionViewAtEnd()
                            }
                        }
                    }
                    ListView {
                        id: matchRuleList
                        Layout.fillWidth: true
                        Layout.preferredHeight: Math.min(contentHeight, 125)
                        model: matchRows
                        clip: true
                        spacing: 4
                        ScrollBar.vertical: ScrollBar {}
                        delegate: RowLayout {
                            id: matchRow
                            required property int index
                            required property string fieldCode
                            required property string customCode
                            required property string ruleValue
                            width: ListView.view.width - 12
                            TemplateComboBox {
                                objectName: "matchRuleField"
                                Layout.preferredWidth: 180
                                textRole: "label"
                                valueRole: "code"
                                model: editor.ruleFields
                                currentIndex: editor.ruleFields.findIndex(field => field.code === matchRow.fieldCode)
                                Accessible.name: qsTr("Match Koha field")
                                onActivated: {
                                    if (currentValue === matchRow.fieldCode)
                                        return
                                    matchRows.set(matchRow.index, {fieldCode: currentValue, customCode: "", ruleValue: ""})
                                    editor.refreshRules()
                                }
                            }
                            TemplateTextField {
                                visible: matchRow.fieldCode === "custom"
                                Layout.preferredWidth: 128
                                maximumLength: 48
                                text: matchRow.customCode
                                onTextEdited: editor.changeRule(matchRow.index, "customCode", text)
                                Accessible.name: qsTr("Custom Koha field")
                            }
                            Label { text: qsTr("equals") }
                            TemplateTextField {
                                objectName: "manualMatchRuleValue"
                                Layout.fillWidth: true
                                enabled: !!matchRow.fieldCode
                                text: matchRow.ruleValue
                                placeholderText: qsTr("Match value")
                                onTextEdited: editor.changeRule(matchRow.index, "ruleValue", text)
                                Accessible.name: placeholderText
                            }
                            ActionIcon {
                                Layout.preferredWidth: 34
                                Layout.preferredHeight: 28
                                icon.source: "qrc:/icons/trash.svg"
                                icon.color: win.dangerColor
                                Accessible.name: qsTr("Remove matching rule")
                                hint: qsTr("Remove matching rule")
                                onClicked: {
                                    matchRows.remove(matchRow.index)
                                    editor.refreshRules()
                                }
                            }
                        }
                    }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 14
                Panel {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 12
                        RowLayout {
                            Label { text: qsTr("Label lines"); font.bold: true; font.pixelSize: 18 }
                            Item { Layout.fillWidth: true }
                            Button { objectName: "addLine"; text: qsTr("Add line"); onClicked: editor.addLine() }
                        }
                        ListView {
                            id: fields
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            model: builderRows
                            spacing: 9
                            clip: true
                            ScrollBar.vertical: ScrollBar {}
                            delegate: Panel {
                                id: builderLine
                                objectName: "templateBuilderLine"
                                required property int colorIndex
                                required property int index
                                required property string code
                                required property string value
                                required property string font
                                required property real points
                                required property bool bold
                                required property bool split
                                required property string prefix
                                required property bool suffix
                                required property bool uppercase
                                required property bool sameLine
                                required property string trimMode
                                required property int trimCount
                                required property int trimOccurrence
                                required property string trimDelimiter
                                readonly property bool trimByLength: trimMode === "firstChars" || trimMode === "lastChars"
                                width: ListView.view.width - 12
                                height: lineContents.implicitHeight + 16
                                Rectangle {
                                    anchors.left: parent.left
                                    anchors.top: parent.top
                                    anchors.bottom: parent.bottom
                                    width: 4
                                    color: win.fieldColor(builderLine.colorIndex)
                                }
                                ColumnLayout {
                                    id: lineContents
                                    anchors.fill: parent
                                    anchors.margins: 8
                                    spacing: 2
                                    RowLayout {
                                        TemplateComboBox {
                                            Layout.preferredWidth: 192
                                            model: editor.choices.map(code => code ? win.fieldName(code) : qsTr("Fixed text")).concat([qsTr("Custom Koha field")])
                                            currentIndex: editor.choices.includes(builderLine.code) ? editor.choices.indexOf(builderLine.code) : editor.choices.length
                                            onActivated: editor.update(builderLine.index, "code", currentIndex === editor.choices.length ? "ZZ" : editor.choices[currentIndex])
                                        }
                                        TemplateTextField {
                                            Layout.fillWidth: true
                                            visible: !editor.choices.includes(builderLine.code)
                                            text: builderLine.code
                                            maximumLength: 48
                                            Accessible.name: qsTr("Custom Koha field")
                                            onEditingFinished: if (text.trim().length) editor.update(builderLine.index, "code", win.fieldKey(text))
                                        }
                                        TemplateTextField {
                                            Layout.fillWidth: true
                                            visible: !builderLine.code
                                            objectName: visible ? "fixedText" : ""
                                            text: builderLine.value
                                            placeholderText: qsTr("Text to print")
                                            onTextEdited: editor.update(builderLine.index, "value", text)
                                        }
                                        TemplateCheckBox {
                                            visible: !!builderLine.code
                                            text: qsTr("Split words")
                                            checked: builderLine.split
                                            onToggled: editor.update(builderLine.index, "split", checked)
                                        }
                                        Item { Layout.fillWidth: true; visible: !!builderLine.code && editor.choices.includes(builderLine.code) }
                                    }
                                    RowLayout {
                                        TemplateComboBox {
                                            Layout.fillWidth: true
                                            model: labels.fonts
                                            currentIndex: labels.fonts.indexOf(builderLine.font)
                                            displayText: builderLine.font
                                            Accessible.name: qsTr("Font")
                                            onActivated: editor.update(builderLine.index, "font", currentText)
                                        }
                                        Label { text: qsTr("pt") }
                                        TemplateSpinBox {
                                            from: 4
                                            to: 96
                                            editable: true
                                            value: builderLine.points
                                            Accessible.name: qsTr("Font size in points")
                                            onValueModified: editor.update(builderLine.index, "points", value)
                                        }
                                        TemplateCheckBox {
                                            text: qsTr("Bold")
                                            checked: builderLine.bold
                                            onToggled: editor.update(builderLine.index, "bold", checked)
                                        }
                                    }
                                    RowLayout {
                                        TemplateComboBox {
                                            visible: !!builderLine.code
                                            Layout.preferredWidth: 118
                                            model: [qsTr("Prefix"), qsTr("Suffix")]
                                            currentIndex: builderLine.suffix ? 1 : 0
                                            Accessible.name: qsTr("Optional text placement")
                                            onActivated: editor.update(builderLine.index, "suffix", currentIndex === 1)
                                        }
                                        TemplateTextField {
                                            Layout.fillWidth: true
                                            visible: !!builderLine.code
                                            placeholderText: builderLine.suffix ? qsTr("Optional suffix") : qsTr("Optional prefix")
                                            Accessible.name: placeholderText
                                            maximumLength: 80
                                            text: builderLine.prefix
                                            onTextEdited: editor.update(builderLine.index, "prefix", text)
                                        }
                                        TemplateCheckBox {
                                            text: qsTr("Uppercase")
                                            checked: builderLine.uppercase
                                            onToggled: editor.update(builderLine.index, "uppercase", checked)
                                        }
                                    }
                                    RowLayout {
                                        visible: !!builderLine.code
                                        Label { text: qsTr("Trim") }
                                        TemplateComboBox {
                                            Layout.preferredWidth: 226
                                            model: [qsTr("None"), qsTr("First N characters"), qsTr("Last N characters"),
                                                qsTr("Before Nth delimiter"), qsTr("After Nth delimiter"),
                                                qsTr("Before last delimiter"), qsTr("After last delimiter")]
                                            currentIndex: Math.max(0, editor.trimModes.indexOf(builderLine.trimMode))
                                            Accessible.name: qsTr("Trim rule")
                                            onActivated: editor.update(builderLine.index, "trimMode", editor.trimModes[currentIndex])
                                        }
                                        TemplateSpinBox {
                                            visible: builderLine.trimByLength
                                            from: 1
                                            to: 1024
                                            editable: true
                                            value: builderLine.trimCount
                                            Accessible.name: qsTr("Number of characters to keep")
                                            onValueModified: editor.update(builderLine.index, "trimCount", value)
                                        }
                                        TemplateSpinBox {
                                            visible: builderLine.trimMode === "beforeNth" || builderLine.trimMode === "afterNth"
                                            from: 1
                                            to: 1024
                                            editable: true
                                            value: builderLine.trimOccurrence
                                            Accessible.name: qsTr("Delimiter occurrence")
                                            onValueModified: editor.update(builderLine.index, "trimOccurrence", value)
                                        }
                                        TemplateTextField {
                                            visible: !!builderLine.trimMode && !builderLine.trimByLength
                                            Layout.fillWidth: true
                                            placeholderText: qsTr("Delimiter")
                                            Accessible.name: qsTr("Delimiter")
                                            maximumLength: 80
                                            text: builderLine.trimDelimiter
                                            onTextEdited: editor.update(builderLine.index, "trimDelimiter", text)
                                        }
                                        Item { Layout.fillWidth: true; visible: !builderLine.trimMode || builderLine.trimByLength }
                                    }
                                    RowLayout {
                                        Button {
                                            objectName: "moveLineUp" + builderLine.index
                                            text: qsTr("Move up")
                                            enabled: builderLine.index > 0
                                            onClicked: { builderRows.move(builderLine.index, builderLine.index - 1, 1); editor.refresh() }
                                        }
                                        Button {
                                            text: qsTr("Move down")
                                            enabled: builderLine.index + 1 < builderRows.count
                                            onClicked: { builderRows.move(builderLine.index, builderLine.index + 1, 1); editor.refresh() }
                                        }
                                        TemplateCheckBox {
                                            objectName: "templateSameLine" + builderLine.index
                                            visible: builderLine.index > 0
                                            text: qsTr("Same line as above")
                                            checked: builderLine.sameLine
                                            onToggled: editor.update(builderLine.index, "sameLine", checked)
                                        }
                                        Item { Layout.fillWidth: true }
                                        Button {
                                            text: qsTr("Remove")
                                            onClicked: { builderRows.remove(builderLine.index); editor.refresh() }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
                Panel {
                    Layout.preferredWidth: 230
                    Layout.fillHeight: true
                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 12
                        Label { text: qsTr("Label preview"); font.bold: true }
                        Caption { Layout.fillWidth: true; text: Object.keys(labels.item).length ? qsTr("Scanned item") : qsTr("Sample item") }
                        LabelPreview {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            rendered: editor.rendered
                            labelWidth: editor.labelDraft.width
                            labelHeight: editor.labelDraft.height
                        }
                        Caption {
                            Layout.fillWidth: true
                            visible: editor.rendered.missingFonts.length > 0
                            text: qsTr("Using substitute fonts for: %1").arg(editor.rendered.missingFonts.join(", "))
                        }
                        Caption { Layout.fillWidth: true; visible: !editor.rendered.fits; text: qsTr("Check that the text fits and the dimensions are valid.") }
                    }
                }
            }
            RowLayout {
                Caption { Layout.fillWidth: true; text: labels.status }
                Button { text: qsTr("Cancel"); onClicked: editor.close() }
                Button { objectName: "saveTemplate"; text: qsTr("Save template"); onClicked: if (labels.saveTemplate(win.branchId, editor.labelDraft)) editor.close() }
            }
        }
    }

    Dialog {
        id: cloneDialog
        objectName: "cloneTemplateDialog"
        focus: true
        width: 360
        property var label: ({})
        title: qsTr("Clone %1").arg(label.name || "")
        anchors.centerIn: Overlay.overlay
        modal: true
        standardButtons: Dialog.Cancel
        contentItem: ColumnLayout {
            Label { text: qsTr("Destination branch") }
            ComboBox { id: destination; Layout.preferredWidth: 285; model: win.branches; textRole: "name"; valueRole: "id" }
            Caption { Layout.fillWidth: true; text: labels.status }
            Button {
                text: qsTr("Clone template")
                Layout.alignment: Qt.AlignRight
                enabled: destination.currentIndex >= 0
                onClicked: if (labels.cloneTemplate(destination.currentValue, cloneDialog.label)) cloneDialog.close()
            }
        }
    }

    Dialog {
        id: deleteDialog
        objectName: "deleteTemplateDialog"
        focus: true
        width: 420
        property var label: ({})
        title: qsTr("Delete %1?").arg(label.name || "")
        anchors.centerIn: Overlay.overlay
        modal: true
        standardButtons: Dialog.Yes | Dialog.Cancel
        onAccepted: labels.removeTemplate(win.branchId, label.id)
    }

    Dialog {
        id: deleteBranchDialog
        objectName: "deleteBranchDialog"
        focus: true
        width: 430
        property var branch: ({})
        title: qsTr("Delete branch %1?").arg(branch.name || "")
        anchors.centerIn: Overlay.overlay
        modal: true
        standardButtons: Dialog.Yes | Dialog.Cancel
        contentItem: ColumnLayout {
            Caption { Layout.fillWidth: true; text: qsTr("This will permanently delete the branch and all of its templates.") }
            Caption {
                Layout.fillWidth: true
                visible: win.results.some(row => win.branchFor(row.record)?.id === deleteBranchDialog.branch.id)
                text: qsTr("Items from this branch will need another matching template.")
            }
        }
        onAccepted: {
            const removedId = branch.id
            if (labels.removeBranch(removedId) && removedId === win.branchId)
                win.selectBranch(win.branches.length ? win.branches[0].id : "")
        }
    }

    Dialog {
        id: newBatchDialog
        title: qsTr("Start a new batch?")
        width: 430
        anchors.centerIn: Overlay.overlay
        modal: true
        standardButtons: Dialog.Yes | Dialog.Cancel
        contentItem: Caption { text: qsTr("The current barcode queue and label edits will be cleared.") }
        onAccepted: win.resetBatch()
    }

    // Settings pages, shown in STACKS's settings popups.
    readonly property Component printSettings: Component {
        ScrollView {
            contentWidth: availableWidth
            clip: true
            ColumnLayout {
                id: printEditor
                width: parent ? parent.width : 0
                spacing: 10
                Component.onCompleted: load()
                property bool inches: true
                function changeUnits(useInches) {
                    if (inches === useInches)
                        return
                    if (stockWidth.text.trim() && Number.isFinite(Number(stockWidth.text)))
                        stockWidth.text = win.dimensionText(Number(stockWidth.text) * (inches ? 25.4 : 1), useInches)
                    if (stockHeight.text.trim() && Number.isFinite(Number(stockHeight.text)))
                        stockHeight.text = win.dimensionText(Number(stockHeight.text) * (inches ? 25.4 : 1), useInches)
                    inches = useInches
                }
                function load() {
                    const settings = labels.printSettings
                    inches = settings.unit !== "mm"
                    stockUnits.currentIndex = inches ? 0 : 1
                    stockWidth.text = win.dimensionText(settings.widthInches * 25.4, inches)
                    stockHeight.text = win.dimensionText(settings.heightInches * 25.4, inches)
                    printerMargins.checked = settings.usePrinterMargins
                    windowsPrintDialog.checked = settings.showWindowsPrintDialog
                    const names = Array.from(labels.printerNames())
                    if (settings.printer && !names.includes(settings.printer))
                        names.push(settings.printer)
                    stockPrinter.model = [{name: qsTr("System default"), value: ""}].concat(
                        names.map(name => ({name: name, value: name})))
                    stockPrinter.currentIndex = Math.max(0, stockPrinter.indexOfValue(settings.printer))
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    Caption { Layout.fillWidth: true; text: qsTr("These dimensions are the starting size for new templates.") }
                    GridLayout {
                        columns: 2
                        Layout.fillWidth: true
                        Label { text: qsTr("Measurement units") }
                        ComboBox {
                            id: stockUnits
                            objectName: "stockUnits"
                            Layout.fillWidth: true
                            model: [qsTr("Inches"), qsTr("Millimeters")]
                            Accessible.name: qsTr("Measurement units")
                            onActivated: printEditor.changeUnits(currentIndex === 0)
                        }
                        Label { text: printEditor.inches ? qsTr("Label width (in)") : qsTr("Label width (mm)") }
                        TemplateTextField {
                            id: stockWidth
                            objectName: "stockWidth"
                            Layout.fillWidth: true
                            Accessible.name: printEditor.inches ? qsTr("Label width (in)") : qsTr("Label width (mm)")
                        }
                        Label { text: printEditor.inches ? qsTr("Label height (in)") : qsTr("Label height (mm)") }
                        TemplateTextField {
                            id: stockHeight
                            objectName: "stockHeight"
                            Layout.fillWidth: true
                            Accessible.name: printEditor.inches ? qsTr("Label height (in)") : qsTr("Label height (mm)")
                        }
                        Label { text: qsTr("Preferred printer") }
                        ComboBox {
                            id: stockPrinter
                            Layout.fillWidth: true
                            textRole: "name"
                            valueRole: "value"
                            Accessible.name: qsTr("Preferred printer")
                        }
                    }
                    CheckBox {
                        id: windowsPrintDialog
                        objectName: "showWindowsPrintDialog"
                        visible: Qt.platform.os === "windows"
                        text: qsTr("Show Windows print dialog")
                    }
                    Caption {
                        Layout.fillWidth: true
                        visible: Qt.platform.os !== "windows" || windowsPrintDialog.checked
                        text: qsTr("The preferred printer opens preselected in the system print dialog.")
                    }
                    CheckBox {
                        id: printerMargins
                        objectName: "usePrinterMargins"
                        text: qsTr("Use printer margins")
                    }
                    Caption {
                        Layout.fillWidth: true
                        text: printerMargins.checked
                            ? qsTr("The printer sets the margins when you print. Previews show the template before those margins are applied.")
                            : qsTr("The app uses a 1/16-inch top inset and 1/8-inch side insets.")
                    }
                    Caption { Layout.fillWidth: true; text: win.labels.status; visible: text.length > 0 }
                    RowLayout {
                        Layout.alignment: Qt.AlignRight
                        Button { text: qsTr("Close"); onClicked: win.app.closeSettings() }
                        PrimaryButton {
                            objectName: "savePrintSettings"
                            text: qsTr("Save")
                            onClicked: if (labels.savePrintSettings(Number(stockWidth.text) / (printEditor.inches ? 1 : 25.4),
                                Number(stockHeight.text) / (printEditor.inches ? 1 : 25.4), stockPrinter.currentValue,
                                printEditor.inches ? "in" : "mm", printerMargins.checked, windowsPrintDialog.checked))
                                win.app.closeSettings()
                        }
                    }
                }
            }
        }
    }
    readonly property Component lookupSettings: Component {
        ScrollView {
            contentWidth: availableWidth
            clip: true
            ColumnLayout {
                id: lookupEditor
                width: parent ? parent.width : 0
                spacing: 10
                Component.onCompleted: load()
                function load() {
                    const settings = labels.sipSettings
                    kohaSource.checked = labels.source !== "sip"
                    sipSource.checked = labels.source === "sip"
                    host.text = settings.host || ""
                    port.text = String(settings.port || 6001)
                    institution.text = settings.institution || ""
                    username.text = settings.username || ""
                    password.clear()
                    // TLS by default, so the password is encrypted on the way.
                    tls.checked = settings.host ? settings.tls === true : true
                    checksum.checked = settings.checksum || false
                }
                function save() {
                    if (sipSource.checked && !labels.saveSipSettings({host: host.text, port: Number(port.text), institution: institution.text,
                            username: username.text, password: password.text, tls: tls.checked, checksum: checksum.checked}))
                        return
                    password.clear()
                    if (labels.saveSource(sipSource.checked ? "sip" : "koha"))
                        win.app.closeSettings()
                }
                Caption {
                    Layout.fillWidth: true
                    text: qsTr("Spine Labels looks each barcode up in Koha for its call number, title, author and the rest. All branches use the same connection.")
                }
                RadioButton {
                    id: kohaSource
                    objectName: "lookupKoha"
                    text: qsTr("Koha's REST API, with STACKS's Koha settings")
                }
                Caption {
                    Layout.fillWidth: true
                    Layout.leftMargin: 28
                    visible: kohaSource.checked
                    text: labels.kohaConfigured ? qsTr("Koha is set up. Your Koha account needs the catalogue permission.")
                                                 : qsTr("Koha isn't set up yet. Enter its address in Koha settings.")
                    color: labels.kohaConfigured ? win.secondaryColor : win.colors.edit
                }
                Button {
                    Layout.leftMargin: 28
                    visible: kohaSource.checked
                    text: qsTr("Koha settings…")
                    onClicked: win.app.openSettingsPage("koha")
                }
                RadioButton {
                    id: sipSource
                    objectName: "lookupSip"
                    text: qsTr("SIP2")
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.leftMargin: 28
                    visible: sipSource.checked
                    spacing: 8
                    GridLayout {
                        columns: 2
                        Layout.fillWidth: true
                        columnSpacing: 14
                        Label { text: qsTr("SIP server address") }
                        TemplateTextField { id: host; objectName: "sipHost"; Layout.fillWidth: true; Accessible.name: qsTr("SIP server address") }
                        Label { text: qsTr("Port") }
                        TemplateTextField { id: port; objectName: "sipPort"; Layout.fillWidth: true; Accessible.name: qsTr("Port"); validator: IntValidator { bottom: 1; top: 65535 } }
                        Label { text: qsTr("SIP institution code") }
                        TemplateTextField { id: institution; objectName: "sipInstitution"; Layout.fillWidth: true; Accessible.name: qsTr("SIP institution code") }
                        Label { text: qsTr("SIP username") }
                        TemplateTextField { id: username; objectName: "sipUsername"; Layout.fillWidth: true; Accessible.name: qsTr("SIP username") }
                        Label { text: qsTr("SIP password") }
                        TemplateTextField { id: password; objectName: "sipPassword"; Layout.fillWidth: true; echoMode: TextInput.Password; Accessible.name: qsTr("SIP password") }
                    }
                    CheckBox { id: tls; objectName: "sipTls"; text: qsTr("Use TLS") }
                    Caption {
                        Layout.fillWidth: true
                        Layout.topMargin: -6
                        leftPadding: 30
                        visible: !tls.checked
                        color: win.colors.edit
                        text: qsTr("Without TLS, the username and password cross the network unencrypted.")
                    }
                    CheckBox { id: checksum; text: qsTr("Use SIP checksums") }
                    Caption {
                        Layout.fillWidth: true
                        text: (Qt.platform.os === "windows"
                               ? qsTr("The password is kept in Windows Credential Manager, encrypted for your Windows account, and never in STACKS's files.")
                               : qsTr("The password is kept in your keyring, and never in STACKS's files."))
                              + " " + qsTr("Leave it blank to keep the saved one; it's only sent to the server and username it was saved for.")
                    }
                    Button {
                        objectName: "forgetSipPassword"
                        visible: (labels.sipSettings.host || "") !== ""
                        text: qsTr("Forget password")
                        onClicked: { password.clear(); labels.forgetSipPassword() }
                    }
                }
                Caption { Layout.fillWidth: true; text: labels.status; visible: text.length > 0 }
                RowLayout {
                    Layout.alignment: Qt.AlignRight
                    Button { text: qsTr("Close"); onClicked: { password.clear(); win.app.closeSettings() } }
                    PrimaryButton { objectName: "saveLookup"; text: qsTr("Save"); onClicked: lookupEditor.save() }
                }
            }
        }
    }
    readonly property Component titleWordSettings: Component {
        ScrollView {
            contentWidth: availableWidth
            clip: true
            ColumnLayout {
                id: titleWordsEditor
                width: parent ? parent.width : 0
                spacing: 10
                Component.onCompleted: load()
                function load() { titleWordsInput.text = labels.skippedTitleWords.join("\n") }
                Connections {
                    target: backend.labels
                    function onSkippedTitleWordsChanged() { titleWordsEditor.load() }
                }
                Caption {
                    Layout.fillWidth: true
                    text: qsTr("First word of title skips these words at the start of a title, regardless of capitalization. Enter one word per line, or separate words with commas.")
                }
                Item {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.preferredHeight: 200
                    ScrollView {
                        anchors.fill: parent
                        TextArea {
                            id: titleWordsInput
                            objectName: "skippedTitleWordsInput"
                            Accessible.name: qsTr("Skipped title words")
                            selectByMouse: true
                            wrapMode: TextEdit.Wrap
                        }
                    }
                }
                Caption { Layout.fillWidth: true; text: win.labels.status; visible: text.length > 0 }
                RowLayout {
                    Layout.fillWidth: true
                    Button {
                        text: qsTr("Restore default words")
                        onClicked: titleWordsInput.text = labels.defaultSkippedTitleWords.join("\n")
                    }
                    Item { Layout.fillWidth: true }
                    Button { text: qsTr("Close"); onClicked: win.app.closeSettings() }
                    PrimaryButton {
                        objectName: "saveSkippedTitleWords"
                        text: qsTr("Save")
                        onClicked: {
                            if (labels.saveSkippedTitleWords(titleWordsInput.text))
                                titleWordsEditor.load()
                        }
                    }
                }
            }
        }
    }
}
