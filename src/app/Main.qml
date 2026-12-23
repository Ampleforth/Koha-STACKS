import QtCore
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.impl as Impl
import QtQuick.Layouts
import QtQuick.Dialogs

ApplicationWindow {
    id: win
    width: 1280
    height: 800
    minimumWidth: 960
    minimumHeight: 640
    visible: true
    title: backend.page === "home" ? qsTr("STACKS")
         : backend.page === "selfcheck" ? (backend.selfCheck.settings.libraryName || backend.selfCheck.settings.title)
         : qsTr("%1 · STACKS").arg(win.moduleName(backend.page))
    font.pixelSize: 14

    // The theme's colours (Settings → Appearance; Match Windows by default),
    // given to the controls as their palette: STACKS's own controls
    // (src/app/style) draw themselves like Windows 11's in these colours.
    readonly property var colors: backend.colors
    readonly property bool lightTheme: colors.light
    readonly property color backgroundColor: colors.background
    readonly property color surfaceColor: colors.surface
    readonly property color alternateColor: Qt.tint(colors.surface, Qt.alpha(colors.text, 0.025))
    readonly property color tableHeaderColor: colors.header
    readonly property color activeColor: Qt.tint(colors.surface, Qt.alpha(colors.accent, colors.light ? 0.1 : 0.16))
    readonly property color gridColor: colors.grid
    readonly property color foregroundColor: colors.text
    readonly property color secondaryColor: colors.secondary
    readonly property color selectionColor: colors.accent
    readonly property color dangerColor: colors.remove
    readonly property color successColor: colors.fields[2]
    readonly property color warningColor: colors.fields[4]
    readonly property color infoColor: colors.copy
    readonly property color railColor: colors.rail
    color: backgroundColor
    palette.window: colors.background
    palette.windowText: colors.text
    palette.base: colors.surface
    palette.alternateBase: alternateColor
    palette.button: colors.light ? colors.surface : Qt.tint(colors.surface, Qt.alpha(colors.text, 0.06))
    palette.buttonText: colors.text
    palette.text: colors.text
    palette.placeholderText: colors.secondary
    palette.highlight: colors.accent
    palette.highlightedText: colors.highlightText
    palette.accent: colors.accent
    palette.mid: colors.outline
    palette.midlight: colors.grid
    palette.dark: colors.outline
    palette.light: colors.surface
    palette.shadow: "#000000"
    palette.link: colors.accent
    palette.toolTipBase: colors.light ? colors.header : Qt.lighter(colors.surface, 1.12)
    palette.toolTipText: colors.text
    Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, win.lightTheme ? 0.3 : 0.5) }

    // The start screen's five menus, in order, and the modules in each. A
    // module can be in more than one. The ribbon shows the menu it was opened
    // from; Alt+1 to Alt+7 open each module on its own menu, its home.
    readonly property var categories: [
        {id: "circulation", name: qsTr("Circulation"), icon: "qrc:/icons/circulation.svg",
         description: qsTr("Check items in and out of Koha with the reader, put barcodes on new tags, and rewrite older tags as items come back."),
         modules: ["staffcirc", "writer", "retagger"]},
        {id: "cataloging", name: qsTr("Cataloging"), icon: "qrc:/icons/cataloging.svg",
         description: qsTr("Print spine labels from Koha, put barcodes on new tags, and see everything on a tag."),
         modules: ["labels", "writer", "inspector"]},
        {id: "wand", name: qsTr("Wand"), icon: "qrc:/icons/wand.svg",
         description: qsTr("Take the wand along the shelves: rewrite older tags, take inventory against Koha, and put the shelves in order."),
         modules: ["retagger", "inventory", "shelforder"]},
        {id: "other", name: qsTr("Other"), icon: "qrc:/icons/other.svg",
         description: qsTr("See everything on a tag, rewrite older tags, and write new ones."),
         modules: ["inspector", "retagger", "writer"]},
        {id: "selfcheck", name: qsTr("Self Check"), icon: "qrc:/icons/selfcheck.svg",
         description: qsTr("Turn this computer and its reader into a self-checkout kiosk for patrons, and see what the kiosk has done."),
         modules: ["selfchecksettings", "selfcheck", "kioskstats"]}
    ]
    readonly property var modules: ({
        retagger: {name: qsTr("Retagger"), icon: "qrc:/retagger.svg", shortcut: "Alt+1", home: "wand",
                   description: qsTr("Rewrite older library tags (ITG 16, Tech Logic, 3M, Danish and others) as ISO 28560-2.")},
        inventory: {name: qsTr("Inventory"), icon: "qrc:/inventory.svg", shortcut: "Alt+2", home: "wand",
                    description: qsTr("Pull a shelf list from Koha, scan the shelves, and see what's missing and what needs attention.")},
        shelforder: {name: qsTr("Shelf Order"), icon: "qrc:/shelforder.svg", shortcut: "Alt+3", home: "wand",
                     description: qsTr("Sweep the wand along the shelves and find the items out of call number order.")},
        inspector: {name: qsTr("Inspector"), icon: "qrc:/inspector.svg", shortcut: "Alt+4", home: "cataloging",
                    description: qsTr("See everything on a tag without changing it: chip, security (AFI), data format, every field and byte.")},
        writer: {name: qsTr("Tag Writer"), icon: "qrc:/writer.svg", shortcut: "Alt+5", home: "circulation",
                 description: qsTr("Scan an item's barcode and write it to a new tag as ISO 28560-2.")},
        staffcirc: {name: qsTr("Staff Circ"), icon: "qrc:/staffcirc.svg", shortcut: "Alt+6", home: "circulation",
                    description: qsTr("Check items in and out in Koha with this reader as its RFID pad, through Koha's RFID plugin.")},
        labels: {name: qsTr("Spine Labels"), icon: "qrc:/spinelabels.svg", shortcut: "Alt+7", home: "cataloging",
                 description: qsTr("Scan barcodes, look the items up in Koha, and print their spine labels from your branches' templates.")},
        selfchecksettings: {name: qsTr("Self Check Settings"), icon: "qrc:/selfchecksettings.svg", shortcut: "", home: "selfcheck",
                            description: qsTr("Your library's name and logo, Koha's SIP2 server, receipts, the events feed, the screensaver, report emails and the staff PIN.")},
        selfcheck: {name: qsTr("Start Kiosk Mode"), icon: "qrc:/selfcheck.svg", shortcut: "", home: "selfcheck",
                    description: qsTr("Fill the screen with Self Check for patrons. Only the exit keys and the staff PIN leave it.")},
        kioskstats: {name: qsTr("Kiosk Stats"), icon: "qrc:/kioskstats.svg", shortcut: "", home: "selfcheck",
                     description: qsTr("Checkouts, renewals, refusals and receipts over any days, by hour, day, week or month; export or email them.")}
    })
    property string category: categories[0].id
    // The module open before the start screen, which the rail offers to go
    // back to.
    property string lastModule: ""
    readonly property var currentCategory: categories.find(entry => entry.id === category) || categories[0]
    // Settings tabs, by name.
    readonly property var settingsPages: ({reader: 0, koha: 1, inventory: 2, formats: 3, iso: 4, labelPrint: 5,
                                           labelLookup: 6, titleWords: 7, sound: 8, appearance: 9, about: 10})

    // One settings page in its own popup, by name, as the ribbon opens them.
    function openSettingsPage(name) {
        settingsEditor.editOne(settingsPages[name])
    }
    function closeSettings() {
        settingsEditor.close()
    }

    // Runs something that asks Koha, once someone is signed in there: the
    // sign-in form comes first when nobody is. The demo doesn't ask Koha.
    function withKoha(run) {
        if (backend.demo || koha.signedIn)
            run()
        else
            signInDialog.start(run)
    }
    function signInToKoha(run, cancelled) {
        signInDialog.start(run, cancelled)
    }
    // A new inventory or shelf order report, or Koha's address first.
    function newReport(target) {
        if (target.kohaConfigured)
            withKoha(() => pullDialog.start(target))
        else
            settingsEditor.editOne(settingsPages.koha)
    }

    // All the settings, opened at the page that fits the open module.
    function openSettings() {
        settingsEditor.edit(backend.page === "inventory" || backend.page === "shelforder" ? settingsPages.inventory
                            : backend.page === "labels" ? settingsPages.labelPrint : settingsPages.reader)
    }

    function moduleName(id) {
        return modules[id] ? modules[id].name : qsTr("STACKS")
    }

    // Kiosk Mode starts once SIP2 and the staff PIN are set up; until then,
    // it says what's missing.
    function startKiosk() {
        const missing = backend.selfCheck.notReady()
        if (missing.length > 0) {
            kioskNotReady.text = missing
            kioskNotReady.open()
            return
        }
        settingsEditor.close()
        selfCheckEditor.close()
        helpDialog.close()
        backend.openPage("selfcheck")
    }
    function openSelfCheckSettings(page) {
        selfCheckEditor.edit(page || 0)
    }
    function closeSelfCheckSettings() {
        selfCheckEditor.close()
    }

    // Opens a module, from a menu when one is given; otherwise the ribbon
    // stays on its menu if the module is there, or goes to the module's home.
    function openModule(id, fromCategory) {
        if (backend.phase === "writing" || !modules[id])
            return
        if (id === "selfchecksettings")
            return openSelfCheckSettings(0)
        if (id === "selfcheck")
            return startKiosk()
        if (fromCategory)
            category = fromCategory
        else if (currentCategory.modules.indexOf(id) < 0)
            category = modules[id].home
        backend.openPage(id)
    }

    // Kiosk Mode: full screen and on top while it runs, then back as it was.
    property int kioskReturnVisibility: Window.Windowed
    property bool inKiosk: false
    function kioskWindow(on) {
        if (on === inKiosk)
            return
        inKiosk = on
        if (on) {
            kioskReturnVisibility = win.visibility === Window.FullScreen ? win.windowedVisibility
                                  : win.visibility === Window.Maximized ? Window.Maximized : Window.Windowed
            win.flags = win.flags | Qt.WindowStaysOnTopHint
            win.visibility = Window.FullScreen
            win.raise()
            win.requestActivate()
        } else {
            win.flags = win.flags & ~Qt.WindowStaysOnTopHint
            win.visibility = kioskReturnVisibility
        }
    }

    // F11: full screen, then back to the window as it was, maximized or not.
    property int windowedVisibility: Window.Windowed
    function toggleFullScreen() {
        if (win.visibility === Window.FullScreen) {
            win.visibility = win.windowedVisibility
        } else {
            win.windowedVisibility = win.visibility === Window.Maximized ? Window.Maximized : Window.Windowed
            win.visibility = Window.FullScreen
        }
    }

    // What a module is busy with, for its card on the start screen.
    function moduleNote(id) {
        switch (id) {
        case "inventory":
            return inv.state === "ready"
                ? qsTr("In progress: %1 of %2 expected items found").arg(number(inv.counts.foundExpected)).arg(number(inv.counts.expected)) : ""
        case "shelforder":
            return shelf.state === "ready" && (shelf.counts.scans || 0) > 0
                ? qsTr("In progress: %1 scanned, %2 out of place").arg(number(shelf.counts.scans)).arg(number(shelf.counts.misplaced)) : ""
        case "writer":
            return (writer.counts.written || 0) > 0 ? qsTr("This session: %1 written").arg(number(writer.counts.written)) : ""
        case "staffcirc":
            return circ.kohaState === "connected" ? qsTr("Koha is using the reader") : ""
        case "labels":
            return labelsPage.queueCount > 0 ? qsTr("%Ln barcode(s) waiting to print", "", labelsPage.queueCount) : ""
        case "selfcheck":
            return backend.selfCheck.notReady().length > 0 ? qsTr("Not set up yet") : ""
        }
        return ""
    }

    Connections {
        target: backend
        function onPageChanged() {
            if (backend.page !== "home" && backend.page !== "selfcheck")
                win.lastModule = backend.page
            win.kioskWindow(backend.page === "selfcheck")
        }
    }

    readonly property var last: backend.lastResult
    readonly property bool hasResult: last.outcome !== undefined
    readonly property bool tagPresent: backend.fieldCount > 0
    readonly property var inv: backend.inventory
    readonly property var shelf: backend.shelf
    readonly property var writer: backend.writer
    readonly property var circ: backend.staffCirc
    // The inventory the open page shows: Inventory's or Shelf Order's.
    readonly property var koha: backend.koha
    // The signed-in name: the theme's accent, readable on its panels.
    readonly property color accountColor: infoColor
    readonly property var pageInv: backend.page === "shelforder" ? backend.shelf : backend.inventory
    readonly property bool onTool: backend.page !== "home"
    property string dismissedUpdate: ""
    readonly property bool dialogOpen: settingsEditor.opened || helpDialog.opened || pullDialog.opened || manualDialog.opened
                                       || signInDialog.opened
                                       || selfCheckEditor.opened
                                       || readerTestDialog.opened || themeEditor.opened
                                       || clearDialog.opened || quitDialog.opened || endDialog.opened || sweepDialog.opened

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

    function writerColor(outcome) {
        switch (outcome) {
        case "written": return successColor
        case "already": return selectionColor
        case "occupied": return warningColor
        default: return dangerColor
        }
    }

    function writerLabel(outcome) {
        switch (outcome) {
        case "written": return qsTr("Written")
        case "already": return qsTr("Already on tag")
        case "occupied": return qsTr("Holds data")
        default: return qsTr("Failed")
        }
    }

    // Staff Circ: the colour of Koha's answer about an item.
    function kohaColor(state) {
        switch (state) {
        case "out":
        case "in": return successColor
        case "checking": return secondaryColor
        case "stillOut":
        case "error": return warningColor
        case "unchecked": return infoColor
        default: return dangerColor
        }
    }

    // Tag Writer on the simulated reader: a made-up barcode, as if scanned.
    function demoBarcode() {
        if (!backend.simulator || backend.page !== "writer")
            return
        writerBarcode.text = writer.sampleBarcode()
        writerBarcode.accepted()
        writerBarcode.forceActiveFocus()
    }

    function formatColor(key) {
        switch (key) {
        case "itg16": return colors.fields[1]
        case "techlogic": return colors.edit
        case "danish": return colors.copy
        case "3m": return foregroundColor
        case "iso": return selectionColor
        case "interrupted": return warningColor
        default: return secondaryColor
        }
    }

    function listColor(list) {
        switch (list) {
        case "found":
        case "order": return successColor
        case "unknown": return warningColor
        case "missing":
        case "nocall":
        case "sequence": return secondaryColor
        default: return dangerColor
        }
    }

    function listLabel(list) {
        switch (list) {
        case "missing": return qsTr("Missing")
        case "problems": return qsTr("Problems")
        case "unknown": return qsTr("Not in report")
        case "misplaced": return qsTr("Out of place")
        case "sequence": return qsTr("All scans")
        case "scanned": return qsTr("Scanned")
        default: return qsTr("Found")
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

    function readerSummary() {
        const s = backend.settings
        if (backend.simulator)
            return qsTr("simulated (no hardware)")
        if (s.reader === "tcp")
            return qsTr("FEIG network reader at %1, port %2").arg(s.networkHost || qsTr("(no address)")).arg(s.networkPort)
        return qsTr("FEIG USB reader")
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

    function scanHeadline() {
        const scan = inv.lastScan
        if (inv.state !== "ready")
            return qsTr("No report yet")
        if (scan.list === undefined) {
            if (backend.readerState === "trouble")
                return qsTr("The reader can't look for tags")
            if (backend.readerState !== "ready")
                return backend.running ? qsTr("Waiting for the reader") : qsTr("Reading is paused")
            return qsTr("Scan the first item")
        }
        const again = scan.repeat ? qsTr(" (scanned before)") : ""
        switch (scan.list) {
        case "found": return qsTr("On the list") + again
        case "unknown": return qsTr("Not in the report") + again
        case "failed": return qsTr("Couldn't read the tag")
        default: return (scan.barcode ? qsTr("Problem item") : qsTr("No item ID on the tag")) + again
        }
    }

    function shelfHeadline() {
        const scan = shelf.lastScan
        if (shelf.state !== "ready")
            return qsTr("No report yet")
        if (scan.list === undefined) {
            if (backend.readerState === "trouble")
                return qsTr("The reader can't look for tags")
            if (backend.readerState !== "ready")
                return backend.running ? qsTr("Waiting for the reader") : qsTr("Reading is paused")
            return qsTr("Scan the first item on the shelf")
        }
        if (scan.list === "failed")
            return qsTr("Couldn't read the tag")
        const earlier = (scan.earlier || []).length
        if (earlier > 0 && scan.kind === "order")
            return earlier === 1 ? qsTr("An item before this one is out of place") : qsTr("%1 items before this one are out of place").arg(earlier)
        const again = scan.repeat ? qsTr(" (scanned before)") : ""
        switch (scan.kind) {
        case "order": return qsTr("In order") + again
        case "misplaced": return qsTr("Out of place") + again
        case "unknown": return qsTr("Not in the report") + again
        case "nocall": return qsTr("No call number in Koha") + again
        default: return qsTr("No item ID on the tag") + again
        }
    }

    function timeOf(iso) {
        const date = new Date(iso)
        return isNaN(date) ? "" : date.toLocaleTimeString(Qt.locale(), Locale.ShortFormat)
    }

    function number(value) {
        return Number(value || 0).toLocaleString(Qt.locale(), "f", 0)
    }

    function simulate(kind) {
        if (backend.simulator)
            backend.simulate(kind)
    }

    function simulateScan(kind) {
        if (backend.simulator && pageInv.state === "ready")
            backend.simulateScan(kind)
    }

    function goHome() {
        if (backend.phase !== "writing")
            backend.openPage("home")
    }

    property bool quitting: false
    onClosing: function(event) {
        // The kiosk is left only with the exit keys and the staff PIN.
        if (backend.page === "selfcheck") {
            event.accepted = false
            return
        }
        if (backend.phase === "writing") {
            event.accepted = false
            quitDialog.open()
        } else if (!quitting && (labelsPage.queueCount > 0 || labelsPage.editing)) {
            event.accepted = false
            labelsQuitDialog.open()
        }
    }

    Shortcut { sequence: "F1"; onActivated: helpDialog.open() }
    Shortcut { sequence: "F11"; onActivated: win.toggleFullScreen() }
    Shortcut { sequence: "Ctrl+Q"; onActivated: win.close() }
    Shortcut { sequence: "Alt+Left"; enabled: win.onTool && !win.dialogOpen; onActivated: win.goHome() }
    Shortcut { sequence: "Alt+1"; enabled: !win.dialogOpen && backend.phase !== "writing"; onActivated: win.openModule("retagger", win.modules.retagger.home) }
    Shortcut { sequence: "Alt+2"; enabled: !win.dialogOpen && backend.phase !== "writing"; onActivated: win.openModule("inventory", win.modules.inventory.home) }
    Shortcut { sequence: "Alt+3"; enabled: !win.dialogOpen && backend.phase !== "writing"; onActivated: win.openModule("shelforder", win.modules.shelforder.home) }
    Shortcut { sequence: "Alt+4"; enabled: !win.dialogOpen && backend.phase !== "writing"; onActivated: win.openModule("inspector", win.modules.inspector.home) }
    Shortcut { sequence: "Alt+5"; enabled: !win.dialogOpen && backend.phase !== "writing"; onActivated: win.openModule("writer", win.modules.writer.home) }
    Shortcut { sequence: "Alt+6"; enabled: !win.dialogOpen && backend.phase !== "writing"; onActivated: win.openModule("staffcirc", win.modules.staffcirc.home) }
    Shortcut { sequence: "Alt+7"; enabled: !win.dialogOpen && backend.phase !== "writing"; onActivated: win.openModule("labels", win.modules.labels.home) }
    Shortcut { sequence: "Ctrl+B"; enabled: backend.page === "writer" && !win.dialogOpen; onActivated: writerBarcode.forceActiveFocus() }
    readonly property bool circSimulator: backend.simulator && backend.page === "staffcirc"
    Shortcut { sequence: "Ctrl+1"; enabled: win.circSimulator; onActivated: win.simulate("iso") }
    Shortcut { sequence: "Ctrl+2"; enabled: win.circSimulator; onActivated: win.simulate("itg16") }
    Shortcut { sequence: "Ctrl+3"; enabled: win.circSimulator; onActivated: win.simulate("3m") }
    Shortcut { sequence: "Ctrl+4"; enabled: win.circSimulator; onActivated: win.circ.simulateKoha(false) }
    Shortcut { sequence: "Ctrl+5"; enabled: win.circSimulator; onActivated: win.circ.simulateKoha(true) }
    readonly property bool writerSimulator: backend.simulator && backend.page === "writer"
    Shortcut { sequence: "Ctrl+1"; enabled: win.writerSimulator; onActivated: win.simulate("blank") }
    Shortcut { sequence: "Ctrl+2"; enabled: win.writerSimulator; onActivated: win.simulate("iso") }
    Shortcut { sequence: "Ctrl+3"; enabled: win.writerSimulator; onActivated: win.simulate("itg16") }
    Shortcut { sequence: "Ctrl+4"; enabled: win.writerSimulator; onActivated: win.simulate("locked") }
    Shortcut { sequence: "Ctrl+5"; enabled: win.writerSimulator; onActivated: win.demoBarcode() }
    Shortcut { sequence: "F5"; enabled: backend.page === "inspector" && !win.dialogOpen; onActivated: backend.readAgain() }
    Shortcut { sequence: "Ctrl+E"; enabled: backend.page === "inspector" && !win.dialogOpen && backend.inspections.length > 0; onActivated: saveInspectionsDialog.open() }
    Shortcut { sequence: "Ctrl+R"; enabled: backend.usesReader && !win.dialogOpen; onActivated: backend.running ? backend.stop() : backend.start() }
    Shortcut {
        sequence: "Ctrl+,"
        onActivated: win.openSettings()
    }
    Shortcut { sequence: "Ctrl+PgDown"; enabled: settingsEditor.opened; onActivated: settingsTabs.currentIndex = (settingsTabs.currentIndex + 1) % settingsTabs.count }
    Shortcut { sequence: "Ctrl+PgUp"; enabled: settingsEditor.opened; onActivated: settingsTabs.currentIndex = (settingsTabs.currentIndex + settingsTabs.count - 1) % settingsTabs.count }
    readonly property bool retagSimulator: backend.simulator && (backend.page === "retagger" || backend.page === "inspector")
    Shortcut { sequence: "Ctrl+1"; enabled: win.retagSimulator; onActivated: win.simulate("itg16") }
    Shortcut { sequence: "Ctrl+2"; enabled: win.retagSimulator; onActivated: win.simulate("techlogic") }
    Shortcut { sequence: "Ctrl+3"; enabled: win.retagSimulator; onActivated: win.simulate("iso") }
    Shortcut { sequence: "Ctrl+4"; enabled: win.retagSimulator; onActivated: win.simulate("blank") }
    Shortcut { sequence: "Ctrl+5"; enabled: win.retagSimulator; onActivated: win.simulate("locked") }
    Shortcut { sequence: "Ctrl+6"; enabled: win.retagSimulator; onActivated: win.simulate("unknown") }
    Shortcut { sequence: "Ctrl+7"; enabled: win.retagSimulator; onActivated: win.simulate("danish") }
    Shortcut { sequence: "Ctrl+8"; enabled: win.retagSimulator; onActivated: win.simulate("3m") }
    Shortcut { sequence: "Ctrl+9"; enabled: win.retagSimulator; onActivated: win.simulate("text") }
    readonly property bool scanSimulator: backend.simulator && backend.page === "inventory" && inv.state === "ready"
    Shortcut { sequence: "Ctrl+1"; enabled: win.scanSimulator; onActivated: win.simulateScan("shelf") }
    Shortcut { sequence: "Ctrl+2"; enabled: win.scanSimulator; onActivated: win.simulateScan("problem") }
    Shortcut { sequence: "Ctrl+3"; enabled: win.scanSimulator; onActivated: win.simulateScan("unknown") }
    Shortcut { sequence: "Ctrl+4"; enabled: win.scanSimulator; onActivated: win.simulateScan("unreadable") }
    Shortcut { sequence: "Ctrl+5"; enabled: win.scanSimulator; onActivated: win.simulateScan("security") }
    readonly property bool shelfSimulator: backend.simulator && backend.page === "shelforder" && shelf.state === "ready"
    Shortcut { sequence: "Ctrl+1"; enabled: win.shelfSimulator; onActivated: win.simulateScan("shelf") }
    Shortcut { sequence: "Ctrl+2"; enabled: win.shelfSimulator; onActivated: win.simulateScan("misplaced") }
    Shortcut { sequence: "Ctrl+3"; enabled: win.shelfSimulator; onActivated: win.simulateScan("unknown") }
    Shortcut { sequence: "Ctrl+4"; enabled: win.shelfSimulator; onActivated: win.simulateScan("unreadable") }
    readonly property bool shelfKeys: backend.page === "shelforder" && !win.dialogOpen
    Shortcut { sequence: "Ctrl+N"; enabled: win.shelfKeys && shelf.state !== "pulling" && shelf.kohaConfigured; onActivated: win.newReport(win.shelf) }
    Shortcut { sequence: "Ctrl+F"; enabled: win.shelfKeys && shelf.state === "ready"; onActivated: shelfFilter.forceActiveFocus() }
    Shortcut { sequence: "Ctrl+B"; enabled: win.shelfKeys && shelf.state === "ready"; onActivated: shelfBarcode.forceActiveFocus() }
    Shortcut { sequence: "Ctrl+E"; enabled: win.shelfKeys && shelf.state === "ready"; onActivated: exportListDialog.start(shelfPage.list) }
    Shortcut { sequence: "Ctrl+0"; enabled: backend.simulator && win.onTool; onActivated: win.simulate("clear") }
    readonly property bool inventoryKeys: backend.page === "inventory" && !win.dialogOpen
    Shortcut { sequence: "Ctrl+N"; enabled: win.inventoryKeys && inv.state !== "pulling" && inv.kohaConfigured; onActivated: win.newReport(win.inv) }
    Shortcut { sequence: "Ctrl+F"; enabled: win.inventoryKeys && inv.state === "ready"; onActivated: listFilter.forceActiveFocus() }
    Shortcut { sequence: "Ctrl+B"; enabled: win.inventoryKeys && inv.state === "ready"; onActivated: barcodeEntry.forceActiveFocus() }
    Shortcut { sequence: "Ctrl+E"; enabled: win.inventoryKeys && inv.state === "ready"; onActivated: exportListDialog.start(inventoryPage.list) }

    // Text boxes, drop-downs and check boxes are drawn by the style.
    component OutlinedTextField: TextField {}
    component OutlinedComboBox: ComboBox {}
    component OutlinedSpinBox: SpinBox {}
    component OutlinedCheckBox: CheckBox {}

    component SimulateButton: Button {
        property string kind
        property bool scan: false
        Layout.fillWidth: true
        onClicked: scan ? win.simulateScan(kind) : win.simulate(kind)
    }

    component EditorDialog: Dialog {
        anchors.centerIn: Overlay.overlay
        modal: true
        closePolicy: Popup.NoAutoClose
    }

    // The reader's state, at the top of the tools that use it.
    component ReaderStatus: ColumnLayout {
        spacing: 8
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
                Layout.fillWidth: true
                text: win.readerHeadline()
                font.weight: Font.DemiBold
                elide: Text.ElideRight
            }
        }
        Caption {
            Layout.fillWidth: true
            text: backend.readerText
            visible: text.length > 0
            maximumLineCount: 3
            elide: Text.ElideRight
        }
    }

    // Fictional tags for the simulated reader (Retagger and Inspector).
    component TagSimulator: Rectangle {
        visible: backend.simulator
        Layout.fillWidth: true
        Layout.topMargin: 6
        implicitHeight: simulatorContent.implicitHeight + 24
        radius: 8
        color: Qt.alpha(win.warningColor, win.lightTheme ? 0.05 : 0.08)
        border.color: Qt.alpha(win.warningColor, 0.45)
        ColumnLayout {
            id: simulatorContent
            anchors.fill: parent
            anchors.margins: 12
            spacing: 6
            Label { text: qsTr("Simulated reader"); font.weight: Font.DemiBold; color: win.warningColor }
            Caption {
                Layout.fillWidth: true
                text: qsTr("Fictional tags (Ctrl+1 to Ctrl+9):")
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
                SimulateButton { kind: "danish"; text: qsTr("Danish") }
                SimulateButton { kind: "3m"; text: qsTr("3M") }
                SimulateButton { kind: "text"; text: qsTr("Plain text") }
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

    // Inspector: a titled list of fields, each a label, a value and a note.
    component FieldGroup: Rectangle {
        id: group
        property string title
        property string subtitle
        property var rows: []
        property color tint: win.foregroundColor
        Layout.fillWidth: true
        implicitHeight: groupContent.implicitHeight + 24
        radius: 8
        color: "transparent"
        border.color: win.gridColor
        ColumnLayout {
            id: groupContent
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 12
            spacing: 6
            RowLayout {
                Layout.fillWidth: true
                spacing: 10
                Label { text: group.title; font.weight: Font.DemiBold; color: group.tint }
                Caption {
                    Layout.fillWidth: true
                    text: group.subtitle
                    elide: Text.ElideRight
                    wrapMode: Text.NoWrap
                }
            }
            Repeater {
                model: group.rows
                delegate: RowLayout {
                    required property var modelData
                    Layout.fillWidth: true
                    spacing: 16
                    Label {
                        Layout.preferredWidth: Math.max(140, Math.min(200, group.width * 0.32))
                        Layout.alignment: Qt.AlignTop
                        text: modelData.label
                        color: win.secondaryColor
                        wrapMode: Text.Wrap
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 1
                        TextEdit {
                            Layout.fillWidth: true
                            text: modelData.value
                            textFormat: TextEdit.PlainText
                            readOnly: true
                            selectByMouse: true
                            wrapMode: TextEdit.WrapAnywhere
                            color: win.foregroundColor
                            selectionColor: win.selectionColor
                            selectedTextColor: win.colors.highlightText
                            font: win.font
                        }
                        Caption {
                            Layout.fillWidth: true
                            visible: text.length > 0
                            text: modelData.note
                        }
                    }
                }
            }
        }
    }

    // One fixed-width column of a list row.
    component CellColumn: ColumnLayout {
        property real columnWidth: 100
        Layout.preferredWidth: columnWidth - 24
        Layout.minimumWidth: columnWidth - 24
        Layout.maximumWidth: columnWidth - 24
        Layout.leftMargin: 12
        Layout.rightMargin: 12
        spacing: 2
    }

    // ---- The start screen's rail, menus and module cards ---------------------

    // A choice down the coloured rail, like the left of an Office program's
    // File page: white text and icon, a lighter band when chosen.
    // The green check mark beside the name of whoever is signed in to Koha.
    component SignedInMark: Image {
        Layout.preferredWidth: 16
        Layout.preferredHeight: 16
        sourceSize: Qt.size(64, 64)
        source: "qrc:/icons/color/signed-in.svg"
        Accessible.role: Accessible.Graphic
        Accessible.name: qsTr("Signed in")
    }

    component AccountPicture: Rectangle {
        implicitWidth: 72
        implicitHeight: 72
        radius: width / 2
        color: Qt.alpha(win.selectionColor, win.lightTheme ? 0.1 : 0.2)
        border.color: Qt.alpha(win.selectionColor, 0.35)
        Impl.IconImage {
            anchors.centerIn: parent
            width: parent.width * 0.55
            height: width
            sourceSize: Qt.size(80, 80)
            source: "qrc:/icons/person.svg"
            color: win.accountColor
        }
    }

    // "Signed in as" and the name, which is its own label: it's shown as it
    // is, never as markup.
    component SignedInLine: RowLayout {
        id: signedInLine
        property int size: 18
        property real nameWidth: 230 // a longer name is cut short
        property string nameObject
        spacing: 6
        Label { text: qsTr("Signed in as"); font.pixelSize: signedInLine.size; font.bold: true }
        Label {
            objectName: signedInLine.nameObject
            Layout.maximumWidth: signedInLine.nameWidth
            text: win.koha.user
            textFormat: Text.PlainText
            font.pixelSize: signedInLine.size
            font.bold: true
            color: win.accountColor
            elide: Text.ElideRight
        }
        SignedInMark { Layout.preferredWidth: signedInLine.size + 2; Layout.preferredHeight: signedInLine.size + 2 }
    }

    component RailButton: AbstractButton {
        id: railButton
        property bool checkMark: false // a green check mark after the text
        Layout.fillWidth: true
        implicitHeight: 42
        leftPadding: 22
        rightPadding: 14
        icon.width: 20
        icon.height: 20
        icon.color: "white"
        Accessible.role: Accessible.Button
        Accessible.name: text
        contentItem: RowLayout {
            spacing: 14
            Impl.IconImage {
                Layout.preferredWidth: 20
                Layout.preferredHeight: 20
                sourceSize: Qt.size(40, 40)
                source: railButton.icon.source
                color: "white"
                visible: railButton.icon.source.toString().length > 0
            }
            Label {
                Layout.fillWidth: !railButton.checkMark
                Layout.maximumWidth: railButton.checkMark ? 130 : Number.POSITIVE_INFINITY
                text: railButton.text
                color: "white"
                font.pixelSize: 15
                font.weight: railButton.checked ? Font.DemiBold : Font.Normal
                elide: Text.ElideRight
            }
            SignedInMark {
                visible: railButton.checkMark
                Layout.leftMargin: -6
                Layout.preferredWidth: 18
                Layout.preferredHeight: 18
            }
            Item { visible: railButton.checkMark; Layout.fillWidth: true }
        }
        background: Rectangle {
            color: railButton.down ? Qt.rgba(1, 1, 1, 0.26)
                 : railButton.checked ? Qt.rgba(1, 1, 1, 0.2)
                 : railButton.hovered ? Qt.rgba(1, 1, 1, 0.1) : "transparent"
            Rectangle {
                visible: railButton.checked
                width: 4
                height: parent.height
                color: "white"
            }
            Rectangle {
                visible: railButton.visualFocus
                anchors.fill: parent
                anchors.margins: 2
                color: "transparent"
                border.width: 2
                border.color: "white"
            }
        }
    }

    // A module on the start screen: its icon, name, what it does, and what
    // it's busy with or its shortcut.
    component ModuleCard: AbstractButton {
        id: card
        required property string moduleId
        readonly property var module: win.modules[moduleId]
        readonly property string note: win.moduleNote(moduleId)
        objectName: "open-" + moduleId
        implicitWidth: 300
        implicitHeight: Math.max(176, cardContent.implicitHeight + topPadding + bottomPadding)
        padding: 18
        text: module.name
        Accessible.role: Accessible.Button
        Accessible.name: text
        Accessible.description: module.description
        // Hovered, the card lifts up and to the left and casts a shadow down
        // and to the right; pressed, it settles most of the way back.
        property real lift: hovered ? (down ? 0.35 : 1) : 0
        Behavior on lift { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
        transform: Translate { x: -1.5 * card.lift; y: -1.5 * card.lift }
        z: lift > 0 ? 1 : 0
        background: Item {
            // A soft shadow from rounded rectangles stacked a pixel apart, so
            // it needs no shader and draws with any graphics backend.
            Repeater {
                model: 6
                delegate: Rectangle {
                    required property int index
                    readonly property real spread: index + 1
                    x: 2.5 * card.lift - spread
                    y: 3 * card.lift - spread
                    width: parent.width + 2 * spread
                    height: parent.height + 2 * spread
                    radius: 8 + spread
                    color: Qt.rgba(0, 0, 0, (win.lightTheme ? 0.035 : 0.09) * card.lift)
                    visible: card.lift > 0
                }
            }
            Rectangle {
                anchors.fill: parent
                radius: 8
                color: card.down ? win.tableHeaderColor : card.hovered ? Qt.tint(win.surfaceColor, Qt.alpha(win.foregroundColor, 0.02)) : win.surfaceColor
                border.width: card.visualFocus ? 2 : 1
                border.color: card.visualFocus ? win.foregroundColor : card.hovered ? win.colors.outline : win.gridColor
            }
        }
        contentItem: ColumnLayout {
            id: cardContent
            spacing: 10
            RowLayout {
                Layout.fillWidth: true
                spacing: 14
                Image {
                    Layout.preferredWidth: 48
                    Layout.preferredHeight: 48
                    sourceSize: Qt.size(96, 96)
                    source: card.module.icon
                    fillMode: Image.PreserveAspectFit
                }
                Label {
                    Layout.fillWidth: true
                    text: card.text
                    font.pixelSize: 18
                    font.weight: Font.DemiBold
                    wrapMode: Text.Wrap
                }
            }
            Caption { Layout.fillWidth: true; text: card.module.description }
            Item { Layout.fillHeight: true }
            Label {
                Layout.fillWidth: true
                text: card.note || card.module.shortcut
                color: card.note ? win.selectionColor : win.secondaryColor
                font.pixelSize: 12
                wrapMode: Text.Wrap
                maximumLineCount: 2
                elide: Text.ElideRight
            }
        }
    }

    // ---- The ribbon -------------------------------------------------------------

    // A tab along the top of the ribbon, underlined in the accent when chosen.
    component RibbonTab: AbstractButton {
        id: ribbonTab
        implicitWidth: tabLabel.implicitWidth + 28
        implicitHeight: 38
        Accessible.role: Accessible.PageTab
        Accessible.name: text
        contentItem: Label {
            id: tabLabel
            text: ribbonTab.text
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            color: ribbonTab.checked ? win.selectionColor : win.foregroundColor
            font.weight: ribbonTab.checked ? Font.DemiBold : Font.Normal
        }
        background: Rectangle {
            radius: 4
            anchors.fill: parent
            anchors.topMargin: 4
            anchors.bottomMargin: 4
            color: ribbonTab.down ? Qt.alpha(win.foregroundColor, 0.08)
                 : ribbonTab.hovered ? Qt.alpha(win.foregroundColor, 0.05) : "transparent"
            Rectangle {
                visible: ribbonTab.checked
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom
                anchors.bottomMargin: -3
                width: Math.max(16, tabLabel.implicitWidth - 8)
                height: 3
                radius: 1.5
                color: win.selectionColor
            }
            Rectangle {
                visible: ribbonTab.visualFocus
                anchors.fill: parent
                radius: 4
                color: "transparent"
                border.width: 2
                border.color: win.foregroundColor
            }
        }
    }

    // A large ribbon button: a colour icon over its name.
    component RibbonButton: AbstractButton {
        id: ribbonButton
        property string hint
        implicitWidth: Math.max(66, Math.min(96, buttonLabel.implicitWidth + 16))
        implicitHeight: 74
        Layout.fillHeight: true
        Accessible.role: Accessible.Button
        Accessible.name: text
        ToolTip.visible: hovered && hint.length > 0
        ToolTip.text: hint
        contentItem: ColumnLayout {
            spacing: 4
            Image {
                Layout.alignment: Qt.AlignHCenter
                Layout.topMargin: 4
                Layout.preferredWidth: 32
                Layout.preferredHeight: 32
                sourceSize: Qt.size(64, 64)
                source: ribbonButton.icon.source
                fillMode: Image.PreserveAspectFit
                opacity: ribbonButton.enabled ? 1 : 0.4
            }
            Label {
                id: buttonLabel
                Layout.fillWidth: true
                Layout.fillHeight: true
                text: ribbonButton.text
                font.pixelSize: 12
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignTop
                wrapMode: Text.Wrap
                maximumLineCount: 2
                lineHeight: 0.9
                color: ribbonButton.enabled ? win.foregroundColor : win.secondaryColor
            }
        }
        background: Rectangle {
            radius: 4
            color: ribbonButton.down ? Qt.alpha(win.foregroundColor, 0.08)
                 : ribbonButton.checked ? win.activeColor
                 : ribbonButton.hovered ? Qt.alpha(win.foregroundColor, 0.05) : "transparent"
            border.color: ribbonButton.checked ? Qt.alpha(win.selectionColor, 0.5) : "transparent"
            Rectangle {
                visible: ribbonButton.visualFocus
                anchors.fill: parent
                radius: 4
                color: "transparent"
                border.width: 2
                border.color: win.foregroundColor
            }
        }
    }

    // A group of ribbon buttons with its name underneath, as in Office.
    component RibbonGroup: ColumnLayout {
        id: ribbonGroup
        default property alias buttons: groupButtons.data
        property string title
        Layout.fillHeight: true
        Layout.fillWidth: false
        spacing: 0
        RowLayout {
            id: groupButtons
            Layout.fillHeight: true
            Layout.leftMargin: 4
            Layout.rightMargin: 4
            spacing: 2
        }
        Label {
            Layout.fillWidth: true
            text: ribbonGroup.title
            font.pixelSize: 11
            color: win.secondaryColor
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideRight
        }
    }

    // A small ribbon button: a colour icon beside its name, stacked three high.
    component RibbonSmallButton: AbstractButton {
        id: smallButton
        property string hint
        implicitWidth: smallRow.implicitWidth + 12
        implicitHeight: 24
        Layout.fillWidth: true
        Accessible.role: Accessible.Button
        Accessible.name: text
        ToolTip.visible: hovered && hint.length > 0
        ToolTip.delay: 500
        ToolTip.text: hint
        contentItem: RowLayout {
            id: smallRow
            spacing: 6
            Image {
                Layout.preferredWidth: 16
                Layout.preferredHeight: 16
                sourceSize: Qt.size(32, 32)
                source: smallButton.icon.source
                opacity: smallButton.enabled ? 1 : 0.4
            }
            Label {
                Layout.fillWidth: true
                text: smallButton.text
                font.pixelSize: 12
                color: smallButton.enabled ? win.foregroundColor : win.secondaryColor
            }
        }
        background: Rectangle {
            radius: 4
            color: smallButton.down ? Qt.alpha(win.foregroundColor, 0.08)
                 : smallButton.hovered ? Qt.alpha(win.foregroundColor, 0.05) : "transparent"
            border.width: smallButton.visualFocus ? 2 : 0
            border.color: win.foregroundColor
        }
    }

    // Small buttons in columns of three, as in Office's ribbon.
    component RibbonStack: GridLayout {
        flow: GridLayout.TopToBottom
        rows: 3
        rowSpacing: 1
        columnSpacing: 2
        Layout.alignment: Qt.AlignTop
        Layout.topMargin: 1
    }

    component RibbonSeparator: Rectangle {
        Layout.preferredWidth: 1
        Layout.fillHeight: true
        Layout.topMargin: 6
        Layout.bottomMargin: 6
        Layout.leftMargin: 4
        Layout.rightMargin: 4
        color: win.gridColor
    }

    RowLayout {
        anchors.fill: parent
        spacing: 0
        // Under the kiosk, nothing: no click, tap or Tab reaches the window.
        visible: backend.page !== "selfcheck"
        enabled: visible

        // ---- Start screen rail ----------------------------------------------
        Rectangle {
            objectName: "rail"
            visible: backend.page === "home"
            Layout.preferredWidth: 236
            Layout.fillHeight: true
            color: win.railColor
            ColumnLayout {
                anchors.fill: parent
                anchors.topMargin: 14
                anchors.bottomMargin: 14
                spacing: 2
                RailButton {
                    objectName: "backToModule"
                    visible: win.lastModule.length > 0
                    icon.source: "qrc:/icons/back.svg"
                    text: qsTr("Back to %1").arg(win.moduleName(win.lastModule))
                    onClicked: win.openModule(win.lastModule)
                }
                RowLayout {
                    Layout.leftMargin: 20
                    Layout.topMargin: 10
                    Layout.bottomMargin: 18
                    spacing: 10
                    Rectangle {
                        Layout.preferredWidth: 44
                        Layout.preferredHeight: 44
                        radius: 8
                        color: "white"
                        Image {
                            anchors.centerIn: parent
                            width: 36
                            height: 36
                            sourceSize: Qt.size(72, 72)
                            source: "qrc:/stacks.svg"
                        }
                    }
                    Label {
                        text: qsTr("STACKS")
                        color: "white"
                        font.pixelSize: 24
                        font.weight: Font.DemiBold
                    }
                }
                Repeater {
                    model: win.categories
                    delegate: RailButton {
                        required property var modelData
                        objectName: "category-" + modelData.id
                        icon.source: modelData.icon
                        text: modelData.name
                        checked: win.category === modelData.id
                        onClicked: win.category = modelData.id
                    }
                }
                Item { Layout.fillHeight: true }
                Rectangle {
                    Layout.fillWidth: true
                    Layout.leftMargin: 20
                    Layout.rightMargin: 20
                    Layout.bottomMargin: 6
                    Layout.preferredHeight: 1
                    color: Qt.rgba(1, 1, 1, 0.3)
                }
                RailButton {
                    objectName: "railKoha"
                    visible: !backend.demo
                    icon.source: "qrc:/icons/person.svg"
                    text: win.koha.signedIn ? win.koha.user : qsTr("Sign in to Koha")
                    checkMark: win.koha.signedIn
                    onClicked: signInDialog.start()
                }
                RailButton {
                    objectName: "railSettings"
                    icon.source: "qrc:/icons/gear.svg"
                    text: qsTr("Settings")
                    onClicked: settingsEditor.edit(win.settingsPages.reader)
                }
                RailButton {
                    icon.source: "qrc:/icons/help.svg"
                    text: qsTr("Help")
                    onClicked: helpDialog.open()
                }
                RailButton {
                    icon.source: "qrc:/icons/info.svg"
                    text: qsTr("About")
                    onClicked: settingsEditor.edit(win.settingsPages.about)
                }
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

            // ---- Ribbon ---------------------------------------------------------
            Rectangle {
                objectName: "ribbon"
                visible: win.onTool
                Layout.fillWidth: true
                implicitHeight: ribbonContent.implicitHeight + 8
                color: win.backgroundColor
                ColumnLayout {
                    id: ribbonContent
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.leftMargin: 8
                    anchors.rightMargin: 8
                    anchors.topMargin: 4
                    spacing: 2
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        // Like Office's File tab: back to the start screen.
                        AbstractButton {
                            id: menuTab
                            objectName: "goHome"
                            enabled: backend.phase !== "writing"
                            implicitWidth: menuLabel.implicitWidth + 28
                            implicitHeight: 30
                            Layout.rightMargin: 6
                            Accessible.role: Accessible.Button
                            Accessible.name: qsTr("Main menu")
                            ToolTip.visible: hovered
                            ToolTip.text: qsTr("Back to the main menu (Alt+Left)")
                            onClicked: win.goHome()
                            contentItem: Label {
                                id: menuLabel
                                text: qsTr("Menu")
                                color: "white"
                                horizontalAlignment: Text.AlignHCenter
                                verticalAlignment: Text.AlignVCenter
                            }
                            background: Rectangle {
                                radius: 4
                                color: menuTab.down ? Qt.darker(win.railColor, 1.2) : menuTab.hovered ? Qt.lighter(win.railColor, 1.12) : win.railColor
                                border.width: menuTab.visualFocus ? 2 : 0
                                border.color: win.foregroundColor
                            }
                        }
                        Repeater {
                            model: win.categories
                            delegate: RibbonTab {
                                required property var modelData
                                objectName: "ribbonTab-" + modelData.id
                                text: modelData.name
                                checked: win.category === modelData.id
                                onClicked: win.category = modelData.id
                            }
                        }
                        Item { Layout.fillWidth: true }
                        Chip {
                            visible: backend.page === "inspector" || backend.page === "shelforder"
                            tint: win.infoColor
                            text: qsTr("Read only")
                        }
                        Chip {
                            objectName: "modeChip"
                            visible: backend.page === "retagger" || backend.page === "writer"
                            readonly property bool writing: backend.page === "writer" || backend.writeTags
                            tint: writing ? win.successColor : win.infoColor
                            text: writing ? qsTr("Writing ISO tags") : qsTr("Read only")
                        }
                        Chip {
                            objectName: "circRetagChip"
                            visible: backend.page === "staffcirc" && backend.settings.circRetag === true
                            tint: win.successColor
                            text: qsTr("Rewriting older tags")
                        }
                        Chip {
                            visible: backend.simulator && backend.usesReader
                            tint: win.warningColor
                            text: qsTr("Simulated reader")
                        }
                        // Who is signed in to Koha, or a way to sign in.
                        Button {
                            id: kohaAccount
                            objectName: "kohaAccount"
                            visible: !backend.demo
                                     && ["inventory", "shelforder", "writer", "staffcirc", "labels"].includes(backend.page)
                            flat: true
                            icon.source: "qrc:/icons/person.svg"
                            text: win.koha.signedIn ? win.koha.user : qsTr("Sign in to Koha")
                            contentItem: RowLayout {
                                spacing: 7
                                Impl.IconImage {
                                    Layout.preferredWidth: 16
                                    Layout.preferredHeight: 16
                                    sourceSize: Qt.size(32, 32)
                                    source: kohaAccount.icon.source
                                    color: win.foregroundColor
                                }
                                Label {
                                    Layout.maximumWidth: 180
                                    text: kohaAccount.text
                                    textFormat: Text.PlainText
                                    font.weight: win.koha.signedIn ? Font.DemiBold : Font.Normal
                                    elide: Text.ElideRight
                                }
                                SignedInMark { visible: win.koha.signedIn }
                            }
                            ToolTip.visible: hovered
                            ToolTip.text: win.koha.signedIn ? qsTr("Signed in to Koha as %1").arg(win.koha.user)
                                                            : (win.koha.message || qsTr("Sign in with your Koha staff account"))
                            onClicked: signInDialog.start()
                        }
                        ActionIcon {
                            objectName: "openHelp"
                            icon.source: "qrc:/icons/help.svg"
                            Accessible.name: qsTr("Help")
                            hint: qsTr("Help (F1)")
                            onClicked: helpDialog.open()
                        }
                    }
                    Rectangle {
                        objectName: "ribbonBody"
                        Layout.fillWidth: true
                        implicitHeight: 98
                        radius: 8
                        color: win.surfaceColor
                        border.color: win.gridColor
                        // Narrow windows scroll the ribbon sideways.
                        Flickable {
                            id: ribbonFlick
                            anchors.fill: parent
                            anchors.margins: 4
                            contentWidth: ribbonRow.implicitWidth
                            contentHeight: height
                            flickableDirection: Flickable.HorizontalFlick
                            boundsBehavior: Flickable.StopAtBounds
                            clip: true
                            ScrollBar.horizontal: ScrollBar { height: 6; policy: ribbonFlick.contentWidth > ribbonFlick.width ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff }
                        RowLayout {
                            id: ribbonRow
                            height: ribbonFlick.height
                            spacing: 0
                            RibbonGroup {
                                title: win.currentCategory.name
                                Repeater {
                                    model: win.currentCategory.modules
                                    delegate: RibbonButton {
                                        required property string modelData
                                        objectName: "ribbon-" + modelData
                                        icon.source: win.modules[modelData].icon
                                        text: win.modules[modelData].name
                                        hint: win.modules[modelData].description
                                              + (win.modules[modelData].shortcut ? " (" + win.modules[modelData].shortcut + ")" : "")
                                        checked: backend.page === modelData
                                        enabled: backend.phase !== "writing" || backend.page === modelData
                                        onClicked: win.openModule(modelData)
                                    }
                                }
                            }

                            // ---- The open module's own commands ----
                            RibbonSeparator {}
                            RibbonGroup {
                                objectName: "ribbonModule"
                                title: win.moduleName(backend.page)
                                // Retagger
                                RibbonButton {
                                    objectName: "ribbonWriteTags"
                                    visible: backend.page === "retagger"
                                    checkable: true
                                    checked: backend.writeTags
                                    icon.source: "qrc:/icons/color/iso-output.svg"
                                    text: qsTr("Write tags")
                                    hint: qsTr("Write ISO data to the tags. Turn it off to see what would be written without changing them.")
                                    onToggled: backend.setWriteTags(checked)
                                }
                                // Tag Writer
                                RibbonButton {
                                    objectName: "ribbonWriterLookup"
                                    visible: backend.page === "writer"
                                    checkable: true
                                    checked: backend.settings.writerLookup === true
                                    icon.source: "qrc:/icons/color/koha-lookup.svg"
                                    text: qsTr("Look up in Koha")
                                    hint: qsTr("Show each barcode's title and call number from Koha before it's written.")
                                    onToggled: backend.setWriterLookup(checked)
                                }
                                // Staff Circ
                                RibbonButton {
                                    objectName: "ribbonCircRetag"
                                    visible: backend.page === "staffcirc"
                                    checkable: true
                                    checked: backend.settings.circRetag === true
                                    icon.source: "qrc:/retagger.svg"
                                    text: qsTr("Rewrite older tags")
                                    hint: qsTr("Rewrite older tags as ISO 28560-2 as soon as they're read, before Koha checks them in or out.")
                                    onToggled: backend.setCircRetag(checked)
                                }
                                RibbonButton {
                                    visible: backend.page === "staffcirc"
                                    enabled: win.circ.kohaState !== "closed"
                                    icon.source: "qrc:/icons/color/security.svg"
                                    text: qsTr("Security")
                                    hint: qsTr("Turn an item's security on or off by hand.")
                                    onClicked: manualDialog.open()
                                }
                                // Inventory and Shelf Order
                                RibbonButton {
                                    objectName: "ribbonNewReport"
                                    visible: backend.page === "inventory" || backend.page === "shelforder"
                                    readonly property var target: backend.page === "shelforder" ? win.shelf : win.inv
                                    icon.source: target.kohaConfigured ? "qrc:/icons/color/new-report.svg" : "qrc:/icons/color/koha-settings.svg"
                                    text: !target.kohaConfigured ? qsTr("Set up Koha")
                                        : backend.page === "shelforder" ? qsTr("New report") : qsTr("New inventory")
                                    hint: qsTr("Pull a shelf list from Koha.")
                                    onClicked: win.newReport(target)
                                }
                                RibbonButton {
                                    visible: backend.page === "inventory"
                                    icon.source: "qrc:/icons/color/end.svg"
                                    text: qsTr("End inventory")
                                    hint: qsTr("Finish this inventory and save its reports.")
                                    onClicked: endDialog.open()
                                }
                                RibbonButton {
                                    visible: backend.page === "shelforder"
                                    enabled: (win.shelf.counts.scans || 0) > 0
                                    icon.source: "qrc:/icons/color/sweep.svg"
                                    text: qsTr("New sweep")
                                    hint: qsTr("Start the shelves again with the same report.")
                                    onClicked: sweepDialog.open()
                                }
                                RibbonButton {
                                    visible: backend.page === "inventory" || backend.page === "shelforder"
                                    icon.source: "qrc:/icons/color/export.svg"
                                    readonly property string list: backend.page === "shelforder" ? shelfPage.list : inventoryPage.list
                                    text: qsTr("Export list")
                                    hint: qsTr("Export the list that's showing as a spreadsheet.")
                                    onClicked: exportListDialog.start(list)
                                }
                                RibbonButton {
                                    visible: backend.page === "inventory" || backend.page === "shelforder"
                                    icon.source: "qrc:/icons/color/save.svg"
                                    text: qsTr("Save reports")
                                    hint: qsTr("Save every list as spreadsheets in one folder.")
                                    onClicked: exportAllDialog.start(false)
                                }
                                // Inspector
                                RibbonButton {
                                    visible: backend.page === "inspector"
                                    enabled: win.tagPresent && backend.running
                                    icon.source: "qrc:/icons/color/read-again.svg"
                                    text: qsTr("Read again")
                                    hint: qsTr("Read the tags on the reader again.")
                                    onClicked: backend.readAgain()
                                }
                                RibbonButton {
                                    visible: backend.page === "inspector"
                                    enabled: inspectorPage.current !== null
                                    icon.source: "qrc:/icons/color/copy.svg"
                                    text: qsTr("Copy")
                                    hint: qsTr("Copy the chosen tag's details.")
                                    onClicked: backend.copyInspection(inspectorPage.selected)
                                }
                                RibbonButton {
                                    visible: backend.page === "inspector"
                                    enabled: backend.inspections.length > 0
                                    icon.source: "qrc:/icons/color/save.svg"
                                    text: qsTr("Save all")
                                    onClicked: saveInspectionsDialog.open()
                                }
                                RibbonButton {
                                    visible: backend.page === "inspector"
                                    enabled: backend.inspections.length > 0
                                    icon.source: "qrc:/icons/color/clear.svg"
                                    text: qsTr("Clear")
                                    onClicked: backend.clearInspections()
                                }
                                // Retagger and Tag Writer results
                                RibbonButton {
                                    visible: backend.page === "retagger" || backend.page === "writer"
                                    enabled: backend.page === "writer" ? writerList.count > 0 : resultList.count > 0
                                    icon.source: "qrc:/icons/color/save.svg"
                                    text: qsTr("Save results")
                                    hint: qsTr("Save this session's results as a spreadsheet.")
                                    onClicked: backend.page === "writer" ? saveWriterResultsDialog.open() : saveResultsDialog.open()
                                }
                                RibbonButton {
                                    visible: backend.page === "retagger" || backend.page === "writer"
                                    enabled: backend.page === "writer" ? writerList.count > 0 : resultList.count > 0
                                    icon.source: "qrc:/icons/color/clear.svg"
                                    text: qsTr("Clear")
                                    onClicked: clearDialog.open()
                                }
                                // Spine Labels
                                RibbonButton {
                                    objectName: "ribbonNewBatch"
                                    visible: backend.page === "labels"
                                    icon.source: "qrc:/icons/color/new-batch.svg"
                                    text: qsTr("New batch")
                                    hint: qsTr("Clear the queue and scan a new batch (Ctrl+L)")
                                    onClicked: labelsPage.newBatch()
                                }
                                RibbonButton {
                                    visible: backend.page === "labels"
                                    enabled: labelsPage.canReview
                                    icon.source: "qrc:/icons/color/review.svg"
                                    text: qsTr("Review labels")
                                    onClicked: labelsPage.review()
                                }
                                RibbonButton {
                                    objectName: "ribbonPrint"
                                    visible: backend.page === "labels"
                                    enabled: labelsPage.canPrint
                                    icon.source: "qrc:/icons/color/print.svg"
                                    text: qsTr("Print")
                                    hint: qsTr("Print the reviewed labels (Ctrl+P)")
                                    onClicked: labelsPage.printBatch()
                                }
                                RibbonButton {
                                    visible: backend.page === "labels"
                                    enabled: labelsPage.hasBranch
                                    icon.source: "qrc:/icons/color/new-template.svg"
                                    text: qsTr("New template")
                                    onClicked: labelsPage.newTemplate()
                                }
                                RibbonButton {
                                    visible: backend.page === "labels"
                                    icon.source: "qrc:/icons/color/add-branch.svg"
                                    text: qsTr("Add branch")
                                    onClicked: labelsPage.addBranch()
                                }
                                RibbonStack {
                                    visible: backend.page === "labels"
                                    RibbonSmallButton {
                                        icon.source: "qrc:/icons/color/import.svg"
                                        text: qsTr("Import templates")
                                        hint: qsTr("Import branches and templates from Spine Labels or Chiroprinter.")
                                        onClicked: labelsPage.importTemplates()
                                    }
                                    RibbonSmallButton {
                                        icon.source: "qrc:/icons/color/export.svg"
                                        enabled: labelsPage.hasBranch
                                        text: qsTr("Export templates")
                                        hint: qsTr("Save branches and templates to share with other computers.")
                                        onClicked: labelsPage.exportTemplates()
                                    }
                                }
                                // Kiosk Stats
                                RibbonButton {
                                    objectName: "ribbonExportStats"
                                    visible: backend.page === "kioskstats"
                                    icon.source: "qrc:/icons/color/export.svg"
                                    text: qsTr("Export")
                                    hint: qsTr("Save the report shown as CSV, for Excel.")
                                    onClicked: statsPage.exportReport()
                                }
                                RibbonButton {
                                    objectName: "ribbonEmailStats"
                                    visible: backend.page === "kioskstats"
                                    enabled: !backend.selfCheck.testing
                                    icon.source: "qrc:/icons/color/review.svg"
                                    text: qsTr("Email report")
                                    hint: qsTr("Email the report shown to the report recipients in Self Check settings.")
                                    onClicked: statsPage.emailReport()
                                }
                                RibbonButton {
                                    visible: backend.page === "kioskstats"
                                    icon.source: "qrc:/icons/color/read-again.svg"
                                    text: qsTr("Refresh")
                                    hint: qsTr("Read the kiosk's log again.")
                                    onClicked: statsPage.refresh()
                                }
                                // Every module keeps its log files in the data folder.
                                RibbonButton {
                                    visible: backend.page !== "labels"
                                    icon.source: "qrc:/icons/color/folder.svg"
                                    text: qsTr("Data folder")
                                    hint: qsTr("Open the folder with STACKS's logs, reports and settings.")
                                    onClicked: backend.openDataFolder()
                                }
                            }

                            // ---- The reader ----
                            RibbonSeparator { visible: backend.usesReader }
                            RibbonGroup {
                                visible: backend.usesReader
                                title: qsTr("Reader")
                                RibbonButton {
                                    objectName: "ribbonReading"
                                    icon.source: backend.running ? "qrc:/icons/color/disconnect.svg" : "qrc:/icons/color/connect.svg"
                                    text: backend.running ? qsTr("Disconnect") : qsTr("Connect")
                                    hint: backend.running ? qsTr("Stop reading and let other programs use the reader (Ctrl+R)")
                                                          : qsTr("Connect to the reader and start reading (Ctrl+R)")
                                    onClicked: backend.running ? backend.stop() : backend.start()
                                }
                                RibbonButton {
                                    objectName: "ribbonTest"
                                    icon.source: "qrc:/icons/color/test.svg"
                                    text: qsTr("Test")
                                    hint: qsTr("Check the connection to the reader and see what it reports.")
                                    onClicked: readerTestDialog.start()
                                }
                                RibbonStack {
                                    RibbonSmallButton {
                                        objectName: "ribbonReaderSettings"
                                        icon.source: "qrc:/icons/color/reader-settings.svg"
                                        text: qsTr("Reader settings")
                                        onClicked: settingsEditor.editOne(win.settingsPages.reader)
                                    }
                                    RibbonSmallButton {
                                        objectName: "ribbonTagFormats"
                                        icon.source: "qrc:/icons/color/formats.svg"
                                        text: qsTr("Tag formats")
                                        hint: qsTr("Which older tag formats STACKS reads.")
                                        onClicked: settingsEditor.editOne(win.settingsPages.formats)
                                    }
                                    RibbonSmallButton {
                                        objectName: "ribbonSounds"
                                        icon.source: "qrc:/icons/color/sound.svg"
                                        text: qsTr("Sounds")
                                        onClicked: settingsEditor.editOne(win.settingsPages.sound)
                                    }
                                }
                            }

                            // ---- Settings for this module, one popup each ----
                            RibbonSeparator {}
                            RibbonGroup {
                                objectName: "ribbonSettings"
                                title: qsTr("Settings")
                                RibbonStack {
                                    RibbonSmallButton {
                                        objectName: "ribbonSelfCheckSettings"
                                        visible: backend.page === "kioskstats"
                                        icon.source: "qrc:/icons/color/settings.svg"
                                        text: qsTr("Self Check settings")
                                        onClicked: win.openSelfCheckSettings(0)
                                    }
                                    RibbonSmallButton {
                                        objectName: "ribbonReportSettings"
                                        visible: backend.page === "kioskstats"
                                        icon.source: "qrc:/icons/color/review.svg"
                                        text: qsTr("Report emails")
                                        onClicked: win.openSelfCheckSettings(5)
                                    }
                                    RibbonSmallButton {
                                        objectName: "ribbonKohaSettings"
                                        visible: ["inventory", "shelforder", "writer", "staffcirc", "labels"].includes(backend.page)
                                        icon.source: "qrc:/icons/color/koha-settings.svg"
                                        text: qsTr("Koha settings")
                                        onClicked: settingsEditor.editOne(win.settingsPages.koha)
                                    }
                                    RibbonSmallButton {
                                        objectName: "ribbonInventoryRules"
                                        visible: backend.page === "inventory" || backend.page === "shelforder"
                                        icon.source: "qrc:/icons/color/inventory-settings.svg"
                                        text: qsTr("Inventory rules")
                                        onClicked: settingsEditor.editOne(win.settingsPages.inventory)
                                    }
                                    RibbonSmallButton {
                                        objectName: "ribbonIsoOutput"
                                        visible: ["retagger", "writer", "staffcirc"].includes(backend.page)
                                        icon.source: "qrc:/icons/color/iso-output.svg"
                                        text: qsTr("ISO output")
                                        hint: qsTr("What STACKS writes to ISO tags.")
                                        onClicked: settingsEditor.editOne(win.settingsPages.iso)
                                    }
                                    RibbonSmallButton {
                                        objectName: "ribbonPrintSettings"
                                        visible: backend.page === "labels"
                                        icon.source: "qrc:/icons/color/print-settings.svg"
                                        text: qsTr("Print settings")
                                        onClicked: settingsEditor.editOne(win.settingsPages.labelPrint)
                                    }
                                    RibbonSmallButton {
                                        objectName: "ribbonLookupSettings"
                                        visible: backend.page === "labels"
                                        icon.source: "qrc:/icons/color/lookup-settings.svg"
                                        text: qsTr("Item lookup")
                                        hint: qsTr("Look items up in Koha or over SIP2.")
                                        onClicked: settingsEditor.editOne(win.settingsPages.labelLookup)
                                    }
                                    RibbonSmallButton {
                                        objectName: "ribbonTitleWords"
                                        visible: backend.page === "labels"
                                        icon.source: "qrc:/icons/color/title-words.svg"
                                        text: qsTr("Title words")
                                        hint: qsTr("Words the first word of a title skips, such as The and A.")
                                        onClicked: settingsEditor.editOne(win.settingsPages.titleWords)
                                    }
                                    RibbonSmallButton {
                                        objectName: "ribbonAppearance"
                                        icon.source: "qrc:/icons/color/appearance.svg"
                                        text: qsTr("Appearance")
                                        onClicked: settingsEditor.editOne(win.settingsPages.appearance)
                                    }
                                    RibbonSmallButton {
                                        objectName: "ribbonAllSettings"
                                        icon.source: "qrc:/icons/color/settings.svg"
                                        text: qsTr("All settings")
                                        hint: qsTr("Settings (Ctrl+,)")
                                        onClicked: win.openSettings()
                                    }
                                }
                            }

                            RibbonSeparator {}
                            RibbonGroup {
                                title: qsTr("Help")
                                RibbonButton {
                                    icon.source: "qrc:/icons/color/help.svg"
                                    text: qsTr("Help")
                                    hint: qsTr("Help (F1)")
                                    onClicked: helpDialog.open()
                                }
                                RibbonButton {
                                    objectName: "ribbonAbout"
                                    icon.source: "qrc:/icons/color/about.svg"
                                    text: qsTr("About")
                                    onClicked: settingsEditor.editOne(win.settingsPages.about)
                                }
                            }
                            Item { Layout.fillWidth: true }
                        }
                        }
                    }
                }
            }

            // An Office-style message bar for a new release.
            Rectangle {
                objectName: "releaseNotice"
                visible: updates.latestVersion.length > 0 && updates.latestVersion !== win.dismissedUpdate
                Layout.fillWidth: true
                Layout.leftMargin: 8
                Layout.rightMargin: 8
                Layout.topMargin: 6
                implicitHeight: releaseNoticeContent.implicitHeight + 12
                radius: 4
                color: Qt.tint(win.surfaceColor, Qt.alpha(win.selectionColor, 0.1))
                border.color: Qt.alpha(win.selectionColor, 0.35)
                RowLayout {
                    id: releaseNoticeContent
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    anchors.rightMargin: 6
                    anchors.topMargin: 6
                    anchors.bottomMargin: 6
                    spacing: 10
                    Impl.IconImage {
                        Layout.preferredWidth: 16
                        Layout.preferredHeight: 16
                        sourceSize: Qt.size(32, 32)
                        source: "qrc:/icons/info.svg"
                        color: win.selectionColor
                    }
                    Label {
                        text: qsTr("UPDATE AVAILABLE")
                        font.pixelSize: 12
                        font.weight: Font.DemiBold
                    }
                    Label {
                        Layout.fillWidth: true
                        text: qsTr("STACKS %1 is available.").arg(updates.latestVersion)
                        elide: Text.ElideRight
                    }
                    Button {
                        text: qsTr("View release")
                        onClicked: Qt.openUrlExternally(updates.releaseUrl)
                    }
                    Button {
                        objectName: "dismissReleaseNotice"
                        text: qsTr("Dismiss")
                        flat: true
                        onClicked: win.dismissedUpdate = updates.latestVersion
                    }
                }
            }

            StackLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.margins: win.onTool ? 8 : 0
                currentIndex: backend.page === "retagger" ? 1 : backend.page === "inventory" ? 2 : backend.page === "inspector" ? 3
                            : backend.page === "shelforder" ? 4 : backend.page === "writer" ? 5
                            : backend.page === "staffcirc" ? 6 : backend.page === "labels" ? 7
                            : backend.page === "kioskstats" ? 8 : 0

                // ---- Start screen: the chosen menu's modules ------------------------
                Item {
                    objectName: "homePage"
                    ScrollView {
                        anchors.fill: parent
                        contentWidth: availableWidth
                        clip: true
                        ColumnLayout {
                            id: homeColumn
                            width: parent.width
                            spacing: 0
                            readonly property real cardWidth: Math.max(240, Math.min(320, (width - 80 - 2 * 16) / 3))
                            RowLayout {
                                Layout.fillWidth: true
                                Layout.leftMargin: 40
                                Layout.rightMargin: 40
                                Layout.topMargin: 36
                                spacing: 16
                                Image {
                                    Layout.preferredWidth: 56
                                    Layout.preferredHeight: 56
                                    sourceSize: Qt.size(112, 112)
                                    source: "qrc:/icons/color/" + win.currentCategory.id + ".svg"
                                }
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2
                                    Label {
                                        objectName: "categoryTitle"
                                        text: win.currentCategory.name
                                        font.pixelSize: 30
                                        font.weight: Font.DemiBold
                                    }
                                    Caption {
                                        Layout.fillWidth: true
                                        text: win.currentCategory.description
                                        font.pixelSize: 15
                                    }
                                }
                            }
                            // A grid, so the cards in a row are the same height, as
                            // wide as its cards, from the left.
                            GridLayout {
                                Layout.fillWidth: false
                                Layout.leftMargin: 40
                                Layout.rightMargin: 40
                                Layout.topMargin: 28
                                columns: Math.max(1, Math.floor((homeColumn.width - 80 + 16) / (homeColumn.cardWidth + 16)))
                                columnSpacing: 16
                                rowSpacing: 16
                                Repeater {
                                    model: win.currentCategory.modules
                                    delegate: ModuleCard {
                                        required property string modelData
                                        moduleId: modelData
                                        Layout.preferredWidth: homeColumn.cardWidth
                                        Layout.fillHeight: true
                                        onClicked: win.openModule(modelData, win.category)
                                    }
                                }
                            }
                            Caption {
                                Layout.fillWidth: true
                                Layout.leftMargin: 40
                                Layout.rightMargin: 40
                                Layout.topMargin: 28
                                Layout.bottomMargin: 28
                                text: qsTr("Reader: %1. It connects when a module that uses it opens, and is free for other programs while the main menu is showing.").arg(win.readerSummary())
                            }
                        }
                    }
                }

                // ---- Retagger -----------------------------------------------------
                RowLayout {
                    spacing: 18

                    Panel {
                        Layout.preferredWidth: 360
                        Layout.fillHeight: true
                        ColumnLayout {
                            anchors.fill: parent
                            anchors.margins: 20
                            spacing: 10

                            ReaderStatus { Layout.fillWidth: true }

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
                                            ? qsTr("Older tags (ITG 16, Tech Logic, 3M, Danish, plain text) are rewritten as ISO 28560-2. A chime plays when the tag is done.")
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

                            TagSimulator { objectName: "simulatorPanel" }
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
                                text: qsTr("Every result is also saved to retag-log.csv in the data folder.")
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
                                        CellColumn {
                                            columnWidth: resultList.formatWidth
                                            Label { text: qsTr("Was"); color: win.secondaryColor; font.bold: true }
                                        }
                                        GridDivider {}
                                        CellColumn {
                                            columnWidth: resultList.resultWidth
                                            Label { text: qsTr("Result"); color: win.secondaryColor; font.bold: true }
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
                                        CellColumn {
                                            columnWidth: resultList.formatWidth
                                            Label {
                                                Layout.fillWidth: true
                                                text: row.modelData.fromName
                                                color: win.formatColor(row.modelData.from)
                                                elide: Text.ElideRight
                                            }
                                        }
                                        GridDivider {}
                                        CellColumn {
                                            id: resultColumn
                                            columnWidth: resultList.resultWidth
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
                                    text: qsTr("Open data folder")
                                    onClicked: backend.openDataFolder()
                                }
                            }
                        }
                    }
                }

                // ---- Inventory ----------------------------------------------------
                RowLayout {
                    id: inventoryPage
                    objectName: "inventoryPage"
                    property string list: "missing"
                    readonly property var model: list === "problems" ? win.inv.problems
                                               : list === "unknown" ? win.inv.unknown
                                               : list === "found" ? win.inv.found : win.inv.missing
                    spacing: 18

                    Panel {
                        Layout.preferredWidth: 360
                        Layout.fillHeight: true
                        ColumnLayout {
                            anchors.fill: parent
                            anchors.margins: 20
                            spacing: 10

                            ReaderStatus { Layout.fillWidth: true }

                            Rectangle {
                                id: scanCard
                                objectName: "scanCard"
                                Layout.fillWidth: true
                                Layout.topMargin: 6
                                implicitHeight: scanContent.implicitHeight + 32
                                radius: 4
                                readonly property var scan: win.inv.lastScan
                                readonly property bool showScan: win.inv.state === "ready" && scan.list !== undefined
                                readonly property color tint: showScan ? win.listColor(scan.list) : win.gridColor
                                color: showScan ? Qt.alpha(tint, win.colors.light ? 0.08 : 0.1) : win.tableHeaderColor
                                border.color: tint
                                border.width: showScan ? 2 : 1
                                ColumnLayout {
                                    id: scanContent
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
                                            objectName: "scanHeadline"
                                            Layout.fillWidth: true
                                            text: win.scanHeadline()
                                            font.pixelSize: 19
                                            font.bold: true
                                            wrapMode: Text.Wrap
                                            color: scanCard.showScan ? scanCard.tint : win.foregroundColor
                                        }
                                    }
                                    Caption {
                                        Layout.fillWidth: true
                                        visible: !scanCard.showScan
                                        text: win.inv.state === "ready"
                                            ? qsTr("Hold the wand over each item's tag, or type or scan its barcode below. Items on the list tick; problem items buzz.")
                                            : qsTr("Pull a report from Koha for the shelves you're checking, then scan them.")
                                    }
                                    Label {
                                        objectName: "scanBarcode"
                                        Layout.fillWidth: true
                                        visible: scanCard.showScan && !!scanCard.scan.barcode
                                        text: scanCard.scan.barcode || ""
                                        font.pixelSize: 24
                                        font.bold: true
                                        font.family: "monospace"
                                        elide: Text.ElideRight
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        visible: scanCard.showScan && scanCard.scan.list !== "failed"
                                        text: scanCard.scan.title || ""
                                        font.bold: true
                                        wrapMode: Text.Wrap
                                        maximumLineCount: 2
                                        elide: Text.ElideRight
                                    }
                                    Caption {
                                        Layout.fillWidth: true
                                        visible: text.length > 0 && scanCard.showScan
                                        text: [scanCard.scan.author, scanCard.scan.callNumber, scanCard.scan.location].filter(part => !!part).join(" · ")
                                        elide: Text.ElideRight
                                        wrapMode: Text.NoWrap
                                    }
                                    Label {
                                        objectName: "scanStatus"
                                        Layout.fillWidth: true
                                        visible: scanCard.showScan && scanCard.scan.list !== "found"
                                        text: scanCard.scan.status || ""
                                        color: scanCard.tint
                                        wrapMode: Text.Wrap
                                    }
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                enabled: win.inv.state === "ready"
                                OutlinedTextField {
                                    id: barcodeEntry
                                    objectName: "barcodeEntry"
                                    Layout.fillWidth: true
                                    placeholderText: qsTr("Barcode (Ctrl+B)")
                                    Accessible.name: qsTr("Barcode")
                                    onAccepted: {
                                        win.inv.addBarcode(text)
                                        clear()
                                    }
                                }
                                Button {
                                    text: qsTr("Add")
                                    enabled: barcodeEntry.text.trim().length > 0
                                    onClicked: barcodeEntry.accepted()
                                }
                            }

                            Item { Layout.fillHeight: true }

                            Button {
                                Layout.alignment: Qt.AlignRight
                                enabled: win.inv.state === "ready"
                                text: backend.running ? qsTr("Pause reading") : qsTr("Resume reading")
                                onClicked: backend.running ? backend.stop() : backend.start()
                            }

                            Rectangle {
                                objectName: "scanSimulatorPanel"
                                visible: backend.simulator && win.inv.state === "ready"
                                Layout.fillWidth: true
                                Layout.topMargin: 6
                                implicitHeight: scanSimulatorContent.implicitHeight + 24
                                radius: 4
                                color: "transparent"
                                border.color: Qt.alpha(win.warningColor, 0.6)
                                ColumnLayout {
                                    id: scanSimulatorContent
                                    anchors.fill: parent
                                    anchors.margins: 12
                                    spacing: 6
                                    Label { text: qsTr("Simulated reader"); font.bold: true; color: win.warningColor }
                                    Caption {
                                        Layout.fillWidth: true
                                        text: qsTr("Fictional items (Ctrl+1 to Ctrl+5):")
                                    }
                                    GridLayout {
                                        Layout.fillWidth: true
                                        columns: 2
                                        columnSpacing: 6
                                        rowSpacing: 6
                                        SimulateButton { scan: true; kind: "shelf"; text: qsTr("On the list") }
                                        SimulateButton { scan: true; kind: "problem"; text: qsTr("Problem item") }
                                        SimulateButton { scan: true; kind: "unknown"; text: qsTr("Not in report") }
                                        SimulateButton { scan: true; kind: "unreadable"; text: qsTr("Blank tag") }
                                        SimulateButton { scan: true; kind: "security"; text: qsTr("Security off") }
                                    }
                                    Button {
                                        Layout.fillWidth: true
                                        text: qsTr("Take the tags away (Ctrl+0)")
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

                        // No report yet.
                        ColumnLayout {
                            anchors.centerIn: parent
                            width: Math.min(parent.width - 60, 460)
                            visible: win.inv.state === "empty"
                            spacing: 12
                            Image {
                                Layout.alignment: Qt.AlignHCenter
                                Layout.preferredWidth: 72
                                Layout.preferredHeight: 72
                                sourceSize: Qt.size(144, 144)
                                source: "qrc:/inventory.svg"
                            }
                            Heading {
                                Layout.alignment: Qt.AlignHCenter
                                text: qsTr("No inventory in progress")
                            }
                            Caption {
                                Layout.fillWidth: true
                                horizontalAlignment: Text.AlignHCenter
                                text: win.inv.kohaConfigured
                                    ? qsTr("Choose the library and shelving location you're checking. STACKS pulls those items from Koha once, then checks every scan against that list without asking Koha again.")
                                    : qsTr("STACKS pulls the list of items from Koha. Enter your Koha staff address in Settings → Koha, then sign in with your Koha account.")
                            }
                            Label {
                                Layout.fillWidth: true
                                horizontalAlignment: Text.AlignHCenter
                                visible: text.length > 0
                                text: win.inv.message
                                wrapMode: Text.Wrap
                                color: win.warningColor
                            }
                            PrimaryButton {
                                objectName: "newInventory"
                                Layout.alignment: Qt.AlignHCenter
                                text: win.inv.kohaConfigured ? qsTr("New inventory…") : qsTr("Set up Koha…")
                                onClicked: win.newReport(win.inv)
                            }
                        }

                        // Pulling.
                        ColumnLayout {
                            anchors.centerIn: parent
                            width: Math.min(parent.width - 60, 460)
                            visible: win.inv.state === "pulling"
                            spacing: 12
                            Heading {
                                Layout.alignment: Qt.AlignHCenter
                                text: qsTr("Pulling the report from Koha…")
                            }
                            ProgressBar {
                                Layout.fillWidth: true
                                from: 0
                                to: Math.max(1, win.inv.pullTotal)
                                value: win.inv.pullDone
                                indeterminate: win.inv.pullTotal === 0
                            }
                            Caption {
                                Layout.fillWidth: true
                                horizontalAlignment: Text.AlignHCenter
                                text: win.inv.pullTotal > 0
                                    ? qsTr("%1 of %2 items. Large reports take a few minutes: Koha is asked in small steps so it isn't overloaded.").arg(win.number(win.inv.pullDone)).arg(win.number(win.inv.pullTotal))
                                    : qsTr("Asking Koha…")
                            }
                            Button {
                                Layout.alignment: Qt.AlignHCenter
                                text: qsTr("Cancel")
                                onClicked: win.inv.cancelPull()
                            }
                        }

                        // The lists.
                        ColumnLayout {
                            anchors.fill: parent
                            anchors.margins: 20
                            spacing: 10
                            visible: win.inv.state === "ready"

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                Heading { text: qsTr("Inventory") }
                                Item { Layout.fillWidth: true }
                                Button {
                                    text: qsTr("New inventory…")
                                    enabled: win.inv.kohaConfigured
                                    onClicked: win.newReport(win.inv)
                                }
                                Button {
                                    objectName: "endInventory"
                                    text: qsTr("End inventory…")
                                    onClicked: endDialog.open()
                                }
                            }
                            Caption {
                                objectName: "inventoryScope"
                                Layout.fillWidth: true
                                text: (win.inv.scope.description || "") + (win.inv.scope.pulledAt
                                      ? qsTr(" · pulled %1").arg(new Date(win.inv.scope.pulledAt).toLocaleString(Qt.locale(), Locale.ShortFormat)) : "")
                                maximumLineCount: 2
                                elide: Text.ElideRight
                            }
                            ProgressBar {
                                Layout.fillWidth: true
                                from: 0
                                to: Math.max(1, win.inv.counts.expected || 0)
                                value: win.inv.counts.foundExpected || 0
                            }
                            Label {
                                objectName: "inventoryProgress"
                                Layout.fillWidth: true
                                text: qsTr("%1 of %2 expected items found").arg(win.number(win.inv.counts.foundExpected)).arg(win.number(win.inv.counts.expected))
                                      + ((win.inv.counts.away || 0) > 0
                                         ? qsTr(" · %1 more aren't expected on the shelf (checked out, lost, withdrawn or elsewhere)").arg(win.number(win.inv.counts.away)) : "")
                                wrapMode: Text.Wrap
                            }
                            RowLayout {
                                objectName: "lastSeenStatus"
                                Layout.fillWidth: true
                                visible: !!win.inv.lastSeen.enabled
                                spacing: 8
                                readonly property var seen: win.inv.lastSeen
                                BusyIndicator {
                                    visible: !!parent.seen.working
                                    running: visible
                                    Layout.preferredWidth: 20
                                    Layout.preferredHeight: 20
                                }
                                Caption {
                                    objectName: "lastSeenText"
                                    Layout.fillWidth: true
                                    text: parent.seen.problem
                                        ? qsTr("Last seen updates stopped: %1").arg(parent.seen.problem)
                                        : qsTr("Last seen in Koha: %1 updated").arg(win.number(parent.seen.updated))
                                          + ((parent.seen.waiting || 0) > 0 ? qsTr(" · %1 waiting").arg(win.number(parent.seen.waiting)) : "")
                                          + ((parent.seen.skipped || 0) > 0 ? qsTr(" · %1 skipped (see the scanned report)").arg(win.number(parent.seen.skipped)) : "")
                                    color: parent.seen.problem ? win.dangerColor : win.secondaryColor
                                    wrapMode: Text.Wrap
                                }
                                Button {
                                    visible: !!parent.seen.problem
                                    text: qsTr("Try again")
                                    onClicked: win.withKoha(() => win.inv.retryLastSeen())
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 6
                                Flow {
                                    Layout.fillWidth: true
                                    spacing: 6
                                    Repeater {
                                        model: ["missing", "problems", "unknown", "found"]
                                        delegate: SegmentButton {
                                            required property string modelData
                                            objectName: "list-" + modelData
                                            readonly property var listModel: modelData === "problems" ? win.inv.problems
                                                                           : modelData === "unknown" ? win.inv.unknown
                                                                           : modelData === "found" ? win.inv.found : win.inv.missing
                                            text: win.listLabel(modelData) + "  " + win.number(listModel.total)
                                            checked: inventoryPage.list === modelData
                                            onClicked: inventoryPage.list = modelData
                                        }
                                    }
                                }
                                OutlinedTextField {
                                    id: listFilter
                                    objectName: "listFilter"
                                    Layout.alignment: Qt.AlignTop
                                    Layout.preferredWidth: 160
                                    placeholderText: qsTr("Filter (Ctrl+F)")
                                    Accessible.name: qsTr("Filter the lists")
                                    text: win.inv.search
                                    onTextEdited: win.inv.search = text
                                }
                            }

                            ListView {
                                id: inventoryList
                                objectName: "inventoryList"
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                clip: true
                                model: inventoryPage.model
                                readonly property real callWidth: Math.max(110, Math.min(200, (width - 12) * 0.26))
                                readonly property real statusWidth: Math.max(130, Math.min(320, (width - 12) * 0.32))
                                ScrollBar.vertical: ScrollBar {}
                                headerPositioning: ListView.OverlayHeader
                                header: GridRow {
                                    z: 2
                                    heading: true
                                    width: inventoryList.width - 12
                                    implicitHeight: 36
                                    visible: inventoryList.count > 0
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
                                        CellColumn {
                                            columnWidth: inventoryList.callWidth
                                            Label { text: qsTr("Call number"); color: win.secondaryColor; font.bold: true }
                                        }
                                        GridDivider {}
                                        CellColumn {
                                            columnWidth: inventoryList.statusWidth
                                            Label {
                                                text: inventoryPage.list === "missing" ? qsTr("Last seen") : qsTr("Status")
                                                color: win.secondaryColor
                                                font.bold: true
                                            }
                                        }
                                    }
                                }
                                delegate: GridRow {
                                    id: entry
                                    required property int index
                                    required property string barcode
                                    required property string title
                                    required property string author
                                    required property string callNumber
                                    required property string location
                                    required property string status
                                    required property string time
                                    alternate: index % 2 !== 0
                                    width: ListView.view.width - 12
                                    height: Math.max(56, Math.max(entryItem.implicitHeight, entryStatus.implicitHeight) + 16)
                                    RowLayout {
                                        anchors.fill: parent
                                        spacing: 0
                                        ColumnLayout {
                                            id: entryItem
                                            Layout.fillWidth: true
                                            Layout.preferredWidth: 1
                                            Layout.leftMargin: 12
                                            Layout.rightMargin: 12
                                            spacing: 2
                                            Label {
                                                Layout.fillWidth: true
                                                text: entry.title
                                                font.bold: true
                                                elide: Text.ElideRight
                                            }
                                            Caption {
                                                Layout.fillWidth: true
                                                text: [entry.barcode, entry.author].filter(part => !!part).join(" · ")
                                                elide: Text.ElideRight
                                                wrapMode: Text.NoWrap
                                            }
                                        }
                                        GridDivider {}
                                        CellColumn {
                                            columnWidth: inventoryList.callWidth
                                            Label {
                                                Layout.fillWidth: true
                                                text: entry.callNumber
                                                font.family: "monospace"
                                                elide: Text.ElideRight
                                            }
                                            Caption {
                                                Layout.fillWidth: true
                                                text: entry.location
                                                elide: Text.ElideRight
                                                wrapMode: Text.NoWrap
                                            }
                                        }
                                        GridDivider {}
                                        CellColumn {
                                            id: entryStatus
                                            columnWidth: inventoryList.statusWidth
                                            Label {
                                                Layout.fillWidth: true
                                                text: entry.status
                                                color: win.listColor(inventoryPage.list)
                                                font.bold: inventoryPage.list !== "missing"
                                                wrapMode: Text.Wrap
                                                maximumLineCount: 3
                                                elide: Text.ElideRight
                                            }
                                            Caption {
                                                Layout.fillWidth: true
                                                visible: entry.time.length > 0
                                                text: qsTr("Scanned %1").arg(win.timeOf(entry.time))
                                            }
                                        }
                                    }
                                }
                                Caption {
                                    anchors.centerIn: parent
                                    width: Math.min(parent.width - 40, 380)
                                    horizontalAlignment: Text.AlignHCenter
                                    visible: inventoryList.count === 0
                                    text: inventoryPage.model.total > 0 ? qsTr("Nothing here matches the filter.")
                                        : inventoryPage.list === "missing" ? qsTr("Every item expected on these shelves has been found.")
                                        : inventoryPage.list === "problems" ? qsTr("No problem items so far. Scanned items whose Koha status needs attention are listed here.")
                                        : inventoryPage.list === "unknown" ? qsTr("Every item scanned so far is in the report.")
                                        : qsTr("Items you scan that are in the report and in order are listed here.")
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                Button {
                                    objectName: "exportList"
                                    text: qsTr("Export %1…").arg(win.listLabel(inventoryPage.list).toLowerCase())
                                    onClicked: exportListDialog.start(inventoryPage.list)
                                }
                                Button {
                                    objectName: "exportAll"
                                    text: qsTr("Save reports…")
                                    onClicked: exportAllDialog.start(false)
                                    ToolTip.visible: hovered
                                    ToolTip.delay: 600
                                    ToolTip.text: qsTr("Missing, problems and every scan, as three CSV files in a folder you choose")
                                }
                                Caption {
                                    objectName: "inventoryMessage"
                                    Layout.fillWidth: true
                                    text: win.inv.message
                                    elide: Text.ElideMiddle
                                    wrapMode: Text.NoWrap
                                    ToolTip.visible: messageHover.hovered && truncated
                                    ToolTip.text: text
                                    HoverHandler { id: messageHover }
                                }
                            }
                        }
                    }
                }

                // ---- Inspector ----------------------------------------------------
                RowLayout {
                    id: inspectorPage
                    objectName: "inspectorPage"
                    property int selected: 0
                    readonly property var current: selected < backend.inspections.length ? backend.inspections[selected] : null
                    readonly property bool readOk: current !== null && current.outcome === "read"
                    spacing: 18

                    // A new tag is shown as soon as it's read.
                    Connections {
                        target: backend
                        function onInspectionsChanged() { inspectorPage.selected = 0 }
                    }

                    Panel {
                        Layout.preferredWidth: 360
                        Layout.fillHeight: true
                        ColumnLayout {
                            anchors.fill: parent
                            anchors.margins: 20
                            spacing: 10

                            ReaderStatus { Layout.fillWidth: true }
                            Caption {
                                Layout.fillWidth: true
                                text: qsTr("Inspector only reads: nothing on the tag is changed.")
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                Layout.topMargin: 6
                                Label { text: qsTr("Tags read"); font.bold: true }
                                Item { Layout.fillWidth: true }
                                Caption { text: win.number(backend.inspections.length) }
                            }

                            ListView {
                                id: inspectedList
                                objectName: "inspectedList"
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                clip: true
                                spacing: 2
                                model: backend.inspections
                                ScrollBar.vertical: ScrollBar {}
                                delegate: Rectangle {
                                    id: inspectedRow
                                    required property var modelData
                                    required property int index
                                    readonly property bool chosen: index === inspectorPage.selected
                                    width: ListView.view.width - 12
                                    height: inspectedRowContent.implicitHeight + 14
                                    radius: 4
                                    color: chosen ? Qt.alpha(win.selectionColor, 0.16) : rowHover.hovered ? win.activeColor : "transparent"
                                    border.color: chosen ? win.selectionColor : "transparent"
                                    ColumnLayout {
                                        id: inspectedRowContent
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        anchors.verticalCenter: parent.verticalCenter
                                        anchors.leftMargin: 10
                                        anchors.rightMargin: 10
                                        spacing: 1
                                        RowLayout {
                                            Layout.fillWidth: true
                                            Label {
                                                Layout.fillWidth: true
                                                text: inspectedRow.modelData.outcome !== "read" ? qsTr("Couldn't read")
                                                    : inspectedRow.modelData.itemId || qsTr("No item ID")
                                                font.bold: true
                                                font.family: inspectedRow.modelData.itemId ? "monospace" : win.font.family
                                                elide: Text.ElideRight
                                            }
                                            Label {
                                                text: inspectedRow.modelData.fromName || ""
                                                color: win.formatColor(inspectedRow.modelData.from)
                                            }
                                        }
                                        Caption {
                                            Layout.fillWidth: true
                                            text: qsTr("%1 · UID %2").arg(win.timeOf(inspectedRow.modelData.time)).arg(inspectedRow.modelData.uid)
                                            elide: Text.ElideRight
                                            wrapMode: Text.NoWrap
                                        }
                                    }
                                    HoverHandler { id: rowHover }
                                    TapHandler { onTapped: inspectorPage.selected = inspectedRow.index }
                                }
                                Caption {
                                    anchors.centerIn: parent
                                    width: Math.min(parent.width - 40, 280)
                                    horizontalAlignment: Text.AlignHCenter
                                    visible: inspectedList.count === 0
                                    text: qsTr("Each tag you place on the reader is listed here.")
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                Button {
                                    objectName: "readAgain"
                                    Layout.fillWidth: true
                                    text: qsTr("Read again")
                                    enabled: win.tagPresent && backend.running
                                    onClicked: backend.readAgain()
                                    ToolTip.visible: hovered
                                    ToolTip.delay: 600
                                    ToolTip.text: qsTr("Read the tags on the reader once more (F5)")
                                }
                                Button {
                                    Layout.fillWidth: true
                                    text: backend.running ? qsTr("Pause reading") : qsTr("Resume reading")
                                    onClicked: backend.running ? backend.stop() : backend.start()
                                }
                            }

                            TagSimulator {}
                        }
                    }

                    Panel {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        ColumnLayout {
                            anchors.fill: parent
                            anchors.margins: 20
                            spacing: 8

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 10
                                BusyIndicator {
                                    visible: backend.phase === "reading"
                                    running: visible
                                    Layout.preferredWidth: 28
                                    Layout.preferredHeight: 28
                                }
                                Label {
                                    objectName: "inspectedItemId"
                                    Layout.fillWidth: true
                                    text: !inspectorPage.current ? qsTr("Place a tag on the reader")
                                        : !inspectorPage.readOk ? qsTr("Couldn't read the tag")
                                        : inspectorPage.current.itemId || qsTr("No item ID")
                                    font.pixelSize: 24
                                    font.bold: true
                                    font.family: inspectorPage.readOk && inspectorPage.current.itemId ? "monospace" : win.font.family
                                    elide: Text.ElideRight
                                }
                                Chip {
                                    visible: inspectorPage.readOk
                                    text: inspectorPage.readOk ? inspectorPage.current.fromName : ""
                                    tint: win.formatColor(inspectorPage.readOk ? inspectorPage.current.from : "")
                                }
                            }
                            Caption {
                                Layout.fillWidth: true
                                visible: inspectorPage.current !== null
                                text: inspectorPage.current ? qsTr("UID %1 · read at %2").arg(inspectorPage.current.uid).arg(win.timeOf(inspectorPage.current.time)) : ""
                            }
                            Label {
                                objectName: "inspectedMessage"
                                Layout.fillWidth: true
                                visible: text.length > 0
                                text: inspectorPage.current ? inspectorPage.current.message || "" : ""
                                color: inspectorPage.readOk ? win.warningColor : win.dangerColor
                                wrapMode: Text.Wrap
                            }
                            Caption {
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                visible: inspectorPage.current === null
                                horizontalAlignment: Text.AlignHCenter
                                verticalAlignment: Text.AlignVCenter
                                text: qsTr("Every tag placed on the reader is read in full: the chip, its security (AFI) and data format bytes, every block, and each field of its library data. Nothing is written.")
                            }

                            ScrollView {
                                id: inspectorScroll
                                objectName: "inspectorDetails"
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                Layout.topMargin: 6
                                visible: inspectorPage.readOk
                                clip: true
                                contentWidth: availableWidth
                                ColumnLayout {
                                    width: inspectorScroll.availableWidth - 12
                                    spacing: 12
                                    FieldGroup {
                                        objectName: "tagFields"
                                        title: qsTr("Tag")
                                        rows: inspectorPage.readOk ? inspectorPage.current.tag : []
                                    }
                                    Repeater {
                                        model: inspectorPage.readOk ? inspectorPage.current.sections : []
                                        delegate: FieldGroup {
                                            required property var modelData
                                            objectName: "formatFields"
                                            title: modelData.title
                                            subtitle: modelData.detail !== modelData.title ? modelData.detail : ""
                                            rows: modelData.fields
                                            tint: win.formatColor(modelData.key)
                                        }
                                    }
                                    Rectangle {
                                        objectName: "memoryDump"
                                        Layout.fillWidth: true
                                        implicitHeight: memoryContent.implicitHeight + 24
                                        radius: 4
                                        color: "transparent"
                                        border.color: win.gridColor
                                        ColumnLayout {
                                            id: memoryContent
                                            anchors.left: parent.left
                                            anchors.right: parent.right
                                            anchors.top: parent.top
                                            anchors.margins: 12
                                            spacing: 3
                                            Label { text: qsTr("Memory"); font.bold: true }
                                            Caption {
                                                Layout.fillWidth: true
                                                Layout.bottomMargin: 4
                                                text: qsTr("Every block, in tag order. If each block's bytes look back to front, change Settings → Reader → Block byte order.")
                                            }
                                            RowLayout {
                                                spacing: 16
                                                Label { Layout.preferredWidth: 44; horizontalAlignment: Text.AlignRight; text: qsTr("Block"); color: win.secondaryColor }
                                                Label { Layout.preferredWidth: 44; horizontalAlignment: Text.AlignRight; text: qsTr("Byte"); color: win.secondaryColor }
                                                Label { Layout.preferredWidth: hexMetrics.advanceWidth * (inspectorPage.readOk ? inspectorPage.current.blockSize * 3 : 12); text: qsTr("Data"); color: win.secondaryColor }
                                                Label { text: qsTr("Text"); color: win.secondaryColor }
                                            }
                                            TextMetrics { id: hexMetrics; font.family: "monospace"; text: "0" }
                                            Repeater {
                                                model: inspectorPage.readOk ? inspectorPage.current.blocks : []
                                                delegate: RowLayout {
                                                    required property var modelData
                                                    spacing: 16
                                                    Label {
                                                        Layout.preferredWidth: 44
                                                        horizontalAlignment: Text.AlignRight
                                                        text: modelData.index
                                                        font.family: "monospace"
                                                        color: win.secondaryColor
                                                    }
                                                    Label {
                                                        Layout.preferredWidth: 44
                                                        horizontalAlignment: Text.AlignRight
                                                        text: modelData.offset
                                                        font.family: "monospace"
                                                        color: win.secondaryColor
                                                    }
                                                    TextEdit {
                                                        Layout.preferredWidth: hexMetrics.advanceWidth * inspectorPage.current.blockSize * 3
                                                        text: modelData.hex
                                                        readOnly: true
                                                        selectByMouse: true
                                                        font.family: "monospace"
                                                        font.pixelSize: win.font.pixelSize
                                                        color: modelData.unreadable ? win.dangerColor : win.foregroundColor
                                                        selectionColor: win.selectionColor
                                                        selectedTextColor: win.colors.highlightText
                                                    }
                                                    Label {
                                                        Layout.preferredWidth: hexMetrics.advanceWidth * (inspectorPage.current.blockSize + 1)
                                                        text: modelData.text
                                                        textFormat: Text.PlainText
                                                        font.family: "monospace"
                                                    }
                                                    Label {
                                                        visible: modelData.locked || modelData.unreadable
                                                        text: modelData.unreadable ? qsTr("unreadable") : qsTr("locked")
                                                        color: modelData.unreadable ? win.dangerColor : win.warningColor
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                Button {
                                    objectName: "copyInspection"
                                    text: qsTr("Copy")
                                    enabled: inspectorPage.current !== null
                                    onClicked: backend.copyInspection(inspectorPage.selected)
                                    ToolTip.visible: hovered
                                    ToolTip.delay: 600
                                    ToolTip.text: qsTr("Copy this tag's details as text")
                                }
                                Button {
                                    objectName: "saveInspections"
                                    text: qsTr("Save all…")
                                    enabled: backend.inspections.length > 0
                                    onClicked: saveInspectionsDialog.open()
                                }
                                Button {
                                    text: qsTr("Clear")
                                    enabled: backend.inspections.length > 0
                                    onClicked: backend.clearInspections()
                                }
                                Caption {
                                    Layout.fillWidth: true
                                    text: backend.status
                                    elide: Text.ElideRight
                                    wrapMode: Text.NoWrap
                                }
                            }
                        }
                    }
                }

                // ---- Shelf Order --------------------------------------------------
                RowLayout {
                    id: shelfPage
                    objectName: "shelfPage"
                    property string list: "misplaced"
                    readonly property var model: list === "unknown" ? win.shelf.unknown
                                               : list === "sequence" ? win.shelf.sequence : win.shelf.misplaced
                    spacing: 18

                    Panel {
                        Layout.preferredWidth: 360
                        Layout.fillHeight: true
                        ColumnLayout {
                            anchors.fill: parent
                            anchors.margins: 20
                            spacing: 10

                            ReaderStatus { Layout.fillWidth: true }

                            Rectangle {
                                id: shelfCard
                                objectName: "shelfCard"
                                Layout.fillWidth: true
                                Layout.topMargin: 6
                                implicitHeight: shelfCardContent.implicitHeight + 32
                                radius: 4
                                readonly property var scan: win.shelf.lastScan
                                readonly property bool showScan: win.shelf.state === "ready" && scan.list !== undefined
                                readonly property var earlier: showScan ? (scan.earlier || []) : []
                                readonly property string kind: scan.list === "failed" ? "problems" : earlier.length > 0 ? "misplaced" : (scan.kind || "")
                                readonly property color tint: showScan ? win.listColor(kind) : win.gridColor
                                color: showScan ? Qt.alpha(tint, win.colors.light ? 0.08 : 0.1) : win.tableHeaderColor
                                border.color: tint
                                border.width: showScan ? 2 : 1
                                ColumnLayout {
                                    id: shelfCardContent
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
                                            objectName: "shelfHeadline"
                                            Layout.fillWidth: true
                                            text: win.shelfHeadline()
                                            font.pixelSize: 19
                                            font.bold: true
                                            wrapMode: Text.Wrap
                                            color: shelfCard.showScan ? shelfCard.tint : win.foregroundColor
                                        }
                                    }
                                    Caption {
                                        Layout.fillWidth: true
                                        visible: !shelfCard.showScan
                                        text: win.shelf.state === "ready"
                                            ? qsTr("Sweep the wand along the shelves in call number order, one tag after the next. Items in order tick; items out of place buzz.")
                                            : qsTr("Pull a report from Koha for the shelves you're putting in order, then sweep them.")
                                    }
                                    Label {
                                        objectName: "shelfCallNumber"
                                        Layout.fillWidth: true
                                        visible: shelfCard.showScan && !!shelfCard.scan.callNumber
                                        text: shelfCard.scan.callNumber || ""
                                        font.pixelSize: 24
                                        font.bold: true
                                        font.family: "monospace"
                                        elide: Text.ElideRight
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        visible: shelfCard.showScan && shelfCard.scan.list !== "failed"
                                        text: shelfCard.scan.title || ""
                                        font.bold: true
                                        wrapMode: Text.Wrap
                                        maximumLineCount: 2
                                        elide: Text.ElideRight
                                    }
                                    Caption {
                                        Layout.fillWidth: true
                                        visible: text.length > 0 && shelfCard.showScan
                                        text: [shelfCard.scan.barcode, shelfCard.scan.author].filter(part => !!part).join(" · ")
                                        elide: Text.ElideRight
                                        wrapMode: Text.NoWrap
                                    }
                                    Label {
                                        objectName: "shelfStatus"
                                        Layout.fillWidth: true
                                        visible: shelfCard.showScan && shelfCard.scan.kind !== "order"
                                        text: shelfCard.scan.status || ""
                                        color: win.listColor(shelfCard.scan.list === "failed" ? "problems" : shelfCard.scan.kind)
                                        wrapMode: Text.Wrap
                                    }
                                    Repeater {
                                        model: shelfCard.earlier
                                        delegate: ColumnLayout {
                                            required property var modelData
                                            Layout.fillWidth: true
                                            Layout.topMargin: 6
                                            spacing: 2
                                            Rectangle {
                                                Layout.fillWidth: true
                                                Layout.bottomMargin: 4
                                                implicitHeight: 1
                                                color: Qt.alpha(win.dangerColor, 0.4)
                                            }
                                            Label {
                                                Layout.fillWidth: true
                                                text: modelData.callNumber || modelData.barcode || ""
                                                font.family: "monospace"
                                                font.bold: true
                                                color: win.dangerColor
                                                elide: Text.ElideRight
                                            }
                                            Caption {
                                                Layout.fillWidth: true
                                                text: modelData.title || ""
                                                elide: Text.ElideRight
                                                wrapMode: Text.NoWrap
                                            }
                                            Label {
                                                Layout.fillWidth: true
                                                text: modelData.status || ""
                                                color: win.dangerColor
                                                wrapMode: Text.Wrap
                                            }
                                        }
                                    }
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                enabled: win.shelf.state === "ready"
                                OutlinedTextField {
                                    id: shelfBarcode
                                    objectName: "shelfBarcode"
                                    Layout.fillWidth: true
                                    placeholderText: qsTr("Barcode (Ctrl+B)")
                                    Accessible.name: qsTr("Barcode")
                                    onAccepted: {
                                        win.shelf.addBarcode(text)
                                        clear()
                                    }
                                }
                                Button {
                                    text: qsTr("Add")
                                    enabled: shelfBarcode.text.trim().length > 0
                                    onClicked: shelfBarcode.accepted()
                                }
                            }


                            Item { Layout.fillHeight: true }

                            Button {
                                Layout.alignment: Qt.AlignRight
                                enabled: win.shelf.state === "ready"
                                text: backend.running ? qsTr("Pause reading") : qsTr("Resume reading")
                                onClicked: backend.running ? backend.stop() : backend.start()
                            }

                            Rectangle {
                                objectName: "shelfSimulatorPanel"
                                visible: backend.simulator && win.shelf.state === "ready"
                                Layout.fillWidth: true
                                Layout.topMargin: 6
                                implicitHeight: shelfSimulatorContent.implicitHeight + 24
                                radius: 4
                                color: "transparent"
                                border.color: Qt.alpha(win.warningColor, 0.6)
                                ColumnLayout {
                                    id: shelfSimulatorContent
                                    anchors.fill: parent
                                    anchors.margins: 12
                                    spacing: 6
                                    Label { text: qsTr("Simulated reader"); font.bold: true; color: win.warningColor }
                                    Caption {
                                        Layout.fillWidth: true
                                        text: qsTr("Fictional items (Ctrl+1 to Ctrl+4):")
                                    }
                                    GridLayout {
                                        Layout.fillWidth: true
                                        columns: 2
                                        columnSpacing: 6
                                        rowSpacing: 6
                                        SimulateButton { scan: true; kind: "shelf"; text: qsTr("Next along") }
                                        SimulateButton { scan: true; kind: "misplaced"; text: qsTr("Out of place") }
                                        SimulateButton { scan: true; kind: "unknown"; text: qsTr("Not in report") }
                                        SimulateButton { scan: true; kind: "unreadable"; text: qsTr("Blank tag") }
                                    }
                                    Button {
                                        Layout.fillWidth: true
                                        text: qsTr("Take the tags away (Ctrl+0)")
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

                        // No report yet.
                        ColumnLayout {
                            anchors.centerIn: parent
                            width: Math.min(parent.width - 60, 460)
                            visible: win.shelf.state === "empty"
                            spacing: 12
                            Image {
                                Layout.alignment: Qt.AlignHCenter
                                Layout.preferredWidth: 72
                                Layout.preferredHeight: 72
                                sourceSize: Qt.size(144, 144)
                                source: "qrc:/shelforder.svg"
                            }
                            Heading {
                                Layout.alignment: Qt.AlignHCenter
                                text: qsTr("No shelf report yet")
                            }
                            Caption {
                                Layout.fillWidth: true
                                horizontalAlignment: Text.AlignHCenter
                                text: win.shelf.kohaConfigured
                                    ? qsTr("Choose the library and shelving location you're putting in order. STACKS pulls their call numbers from Koha once, then checks each item's place as you sweep, without asking Koha again.")
                                    : qsTr("STACKS pulls the call numbers from Koha. Enter your Koha staff address in Settings → Koha, then sign in with your Koha account.")
                            }
                            Label {
                                Layout.fillWidth: true
                                horizontalAlignment: Text.AlignHCenter
                                visible: text.length > 0
                                text: win.shelf.message
                                wrapMode: Text.Wrap
                                color: win.warningColor
                            }
                            PrimaryButton {
                                objectName: "newShelfReport"
                                Layout.alignment: Qt.AlignHCenter
                                text: win.shelf.kohaConfigured ? qsTr("New shelf report…") : qsTr("Set up Koha…")
                                onClicked: win.newReport(win.shelf)
                            }
                        }

                        // Pulling.
                        ColumnLayout {
                            anchors.centerIn: parent
                            width: Math.min(parent.width - 60, 460)
                            visible: win.shelf.state === "pulling"
                            spacing: 12
                            Heading {
                                Layout.alignment: Qt.AlignHCenter
                                text: qsTr("Pulling the report from Koha…")
                            }
                            ProgressBar {
                                Layout.fillWidth: true
                                from: 0
                                to: Math.max(1, win.shelf.pullTotal)
                                value: win.shelf.pullDone
                                indeterminate: win.shelf.pullTotal === 0
                            }
                            Caption {
                                Layout.fillWidth: true
                                horizontalAlignment: Text.AlignHCenter
                                text: win.shelf.pullTotal > 0
                                    ? qsTr("%1 of %2 items. Large reports take a few minutes: Koha is asked in small steps so it isn't overloaded.").arg(win.number(win.shelf.pullDone)).arg(win.number(win.shelf.pullTotal))
                                    : qsTr("Asking Koha…")
                            }
                            Button {
                                Layout.alignment: Qt.AlignHCenter
                                text: qsTr("Cancel")
                                onClicked: win.shelf.cancelPull()
                            }
                        }

                        // The sweep.
                        ColumnLayout {
                            anchors.fill: parent
                            anchors.margins: 20
                            spacing: 10
                            visible: win.shelf.state === "ready"

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                Heading { text: qsTr("Shelf order") }
                                Item { Layout.fillWidth: true }
                                Button {
                                    text: qsTr("New report…")
                                    enabled: win.shelf.kohaConfigured
                                    onClicked: win.newReport(win.shelf)
                                }
                                Button {
                                    objectName: "newSweep"
                                    text: qsTr("New sweep…")
                                    enabled: (win.shelf.counts.scans || 0) > 0
                                    onClicked: sweepDialog.open()
                                }
                            }
                            Caption {
                                objectName: "shelfScope"
                                Layout.fillWidth: true
                                text: (win.shelf.scope.description || "") + (win.shelf.scope.pulledAt
                                      ? qsTr(" · pulled %1").arg(new Date(win.shelf.scope.pulledAt).toLocaleString(Qt.locale(), Locale.ShortFormat)) : "")
                                maximumLineCount: 2
                                elide: Text.ElideRight
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                Label {
                                    objectName: "shelfProgress"
                                    Layout.fillWidth: true
                                    readonly property var counts: win.shelf.counts
                                    text: qsTr("%1 scanned · %2 in order · %3 out of place").arg(win.number(counts.scans)).arg(win.number(counts.inOrder)).arg(win.number(counts.misplaced))
                                          + ((counts.unknown || 0) > 0 ? qsTr(" · %1 not in the report").arg(win.number(counts.unknown)) : "")
                                          + ((counts.noCallNumber || 0) > 0 ? qsTr(" · %1 without a call number").arg(win.number(counts.noCallNumber)) : "")
                                          + ((counts.unreadable || 0) > 0 ? qsTr(" · %1 without an item ID").arg(win.number(counts.unreadable)) : "")
                                    wrapMode: Text.Wrap
                                }
                                OutlinedComboBox {
                                    objectName: "sweepDirection"
                                    Layout.alignment: Qt.AlignTop
                                    Layout.preferredWidth: 190
                                    textRole: "text"
                                    valueRole: "value"
                                    model: [{ text: qsTr("Sweeping left to right"), value: false },
                                            { text: qsTr("Sweeping right to left"), value: true }]
                                    currentIndex: backend.settings.shelfRightToLeft ? 1 : 0
                                    onActivated: backend.saveSettings({ shelfRightToLeft: currentValue })
                                    Accessible.name: qsTr("Sweep direction")
                                    ToolTip.visible: hovered
                                    ToolTip.delay: 600
                                    ToolTip.text: qsTr("Left to right, call numbers go up along the shelf; right to left, they go down")
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 6
                                Flow {
                                    Layout.fillWidth: true
                                    spacing: 6
                                    Repeater {
                                        model: ["misplaced", "unknown", "sequence"]
                                        delegate: SegmentButton {
                                            required property string modelData
                                            objectName: "shelfList-" + modelData
                                            readonly property var listModel: modelData === "unknown" ? win.shelf.unknown
                                                                           : modelData === "sequence" ? win.shelf.sequence : win.shelf.misplaced
                                            text: win.listLabel(modelData) + "  " + win.number(listModel.total)
                                            checked: shelfPage.list === modelData
                                            onClicked: shelfPage.list = modelData
                                        }
                                    }
                                }
                                OutlinedTextField {
                                    id: shelfFilter
                                    objectName: "shelfFilter"
                                    Layout.alignment: Qt.AlignTop
                                    Layout.preferredWidth: 160
                                    placeholderText: qsTr("Filter (Ctrl+F)")
                                    Accessible.name: qsTr("Filter the lists")
                                    text: win.shelf.search
                                    onTextEdited: win.shelf.search = text
                                }
                            }

                            ListView {
                                id: shelfList
                                objectName: "shelfList"
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                clip: true
                                model: shelfPage.model
                                // The scan number only when there's room for the titles too.
                                readonly property bool showPosition: width >= 640
                                readonly property real positionWidth: 64
                                readonly property real callWidth: Math.max(110, Math.min(200, (width - 12) * 0.24))
                                readonly property real statusWidth: Math.max(140, Math.min(340, (width - 12) * 0.34))
                                ScrollBar.vertical: ScrollBar {}
                                headerPositioning: ListView.OverlayHeader
                                header: GridRow {
                                    z: 2
                                    heading: true
                                    width: shelfList.width - 12
                                    implicitHeight: 36
                                    visible: shelfList.count > 0
                                    height: visible ? implicitHeight : 0
                                    RowLayout {
                                        anchors.fill: parent
                                        spacing: 0
                                        CellColumn {
                                            visible: shelfList.showPosition
                                            columnWidth: shelfList.positionWidth
                                            Label { text: qsTr("Scan"); color: win.secondaryColor; font.bold: true }
                                        }
                                        GridDivider { visible: shelfList.showPosition }
                                        Label {
                                            Layout.fillWidth: true
                                            Layout.preferredWidth: 1
                                            Layout.leftMargin: 12
                                            text: qsTr("Item")
                                            color: win.secondaryColor
                                            font.bold: true
                                        }
                                        GridDivider {}
                                        CellColumn {
                                            columnWidth: shelfList.callWidth
                                            Label { text: qsTr("Call number"); color: win.secondaryColor; font.bold: true }
                                        }
                                        GridDivider {}
                                        CellColumn {
                                            columnWidth: shelfList.statusWidth
                                            Label { text: qsTr("Place"); color: win.secondaryColor; font.bold: true }
                                        }
                                    }
                                }
                                delegate: GridRow {
                                    id: shelfEntry
                                    required property int index
                                    required property string barcode
                                    required property string title
                                    required property string author
                                    required property string callNumber
                                    required property string location
                                    required property string status
                                    required property string time
                                    required property string kind
                                    required property int position
                                    alternate: index % 2 !== 0
                                    width: ListView.view.width - 12
                                    height: Math.max(56, Math.max(shelfEntryItem.implicitHeight, shelfEntryStatus.implicitHeight) + 16)
                                    RowLayout {
                                        anchors.fill: parent
                                        spacing: 0
                                        CellColumn {
                                            visible: shelfList.showPosition
                                            columnWidth: shelfList.positionWidth
                                            Label {
                                                text: "#" + shelfEntry.position
                                                color: win.secondaryColor
                                                font.family: "monospace"
                                            }
                                        }
                                        GridDivider { visible: shelfList.showPosition }
                                        ColumnLayout {
                                            id: shelfEntryItem
                                            Layout.fillWidth: true
                                            Layout.preferredWidth: 1
                                            Layout.leftMargin: 12
                                            Layout.rightMargin: 12
                                            spacing: 2
                                            Label {
                                                Layout.fillWidth: true
                                                text: shelfEntry.title
                                                font.bold: true
                                                elide: Text.ElideRight
                                            }
                                            Caption {
                                                Layout.fillWidth: true
                                                text: [shelfEntry.barcode, shelfEntry.author].filter(part => !!part).join(" · ")
                                                elide: Text.ElideRight
                                                wrapMode: Text.NoWrap
                                            }
                                        }
                                        GridDivider {}
                                        CellColumn {
                                            columnWidth: shelfList.callWidth
                                            Label {
                                                Layout.fillWidth: true
                                                text: shelfEntry.callNumber
                                                font.family: "monospace"
                                                elide: Text.ElideRight
                                            }
                                            Caption {
                                                Layout.fillWidth: true
                                                text: shelfEntry.location
                                                elide: Text.ElideRight
                                                wrapMode: Text.NoWrap
                                            }
                                        }
                                        GridDivider {}
                                        CellColumn {
                                            id: shelfEntryStatus
                                            columnWidth: shelfList.statusWidth
                                            Label {
                                                Layout.fillWidth: true
                                                text: shelfEntry.status
                                                color: win.listColor(shelfEntry.kind === "unreadable" ? "problems" : shelfEntry.kind)
                                                font.bold: shelfEntry.kind !== "order"
                                                wrapMode: Text.Wrap
                                                maximumLineCount: 3
                                                elide: Text.ElideRight
                                            }
                                            Caption {
                                                Layout.fillWidth: true
                                                visible: shelfEntry.time.length > 0
                                                text: qsTr("Scanned %1").arg(win.timeOf(shelfEntry.time))
                                            }
                                        }
                                    }
                                }
                                Caption {
                                    anchors.centerIn: parent
                                    width: Math.min(parent.width - 40, 380)
                                    horizontalAlignment: Text.AlignHCenter
                                    visible: shelfList.count === 0
                                    text: shelfPage.model.total > 0 ? qsTr("Nothing here matches the filter.")
                                        : shelfPage.list === "misplaced" ? qsTr("Nothing out of place so far. Items out of call number order are listed here, with where each one belongs.")
                                        : shelfPage.list === "unknown" ? qsTr("Every item scanned so far is in the report. Items from other shelves or collections are listed here.")
                                        : qsTr("Every item you scan is listed here, newest first, with its place on the shelf.")
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                Button {
                                    objectName: "exportShelfList"
                                    text: qsTr("Export %1…").arg(win.listLabel(shelfPage.list).toLowerCase())
                                    onClicked: exportListDialog.start(shelfPage.list)
                                }
                                Button {
                                    objectName: "exportShelfAll"
                                    text: qsTr("Save reports…")
                                    onClicked: exportAllDialog.start(false)
                                    ToolTip.visible: hovered
                                    ToolTip.delay: 600
                                    ToolTip.text: qsTr("Out of place, not in the report and the whole sweep, as three CSV files in a folder you choose")
                                }
                                Caption {
                                    objectName: "shelfMessage"
                                    Layout.fillWidth: true
                                    text: win.shelf.message
                                    elide: Text.ElideMiddle
                                    wrapMode: Text.NoWrap
                                    ToolTip.visible: shelfMessageHover.hovered && truncated
                                    ToolTip.text: text
                                    HoverHandler { id: shelfMessageHover }
                                }
                            }
                        }
                    }
                }

                // ---- Tag Writer ---------------------------------------------------
                RowLayout {
                    id: writerPage
                    objectName: "writerPage"
                    spacing: 18
                    onVisibleChanged: if (visible) writerBarcode.forceActiveFocus()

                    Panel {
                        Layout.preferredWidth: 360
                        Layout.fillHeight: true
                        ColumnLayout {
                            anchors.fill: parent
                            anchors.margins: 20
                            spacing: 10

                            ReaderStatus { Layout.fillWidth: true }

                            RowLayout {
                                Layout.fillWidth: true
                                Layout.topMargin: 6
                                OutlinedTextField {
                                    id: writerBarcode
                                    objectName: "writerBarcode"
                                    Layout.fillWidth: true
                                    placeholderText: qsTr("Barcode (Ctrl+B)")
                                    Accessible.name: qsTr("Barcode for the next tag")
                                    onAccepted: {
                                        if (win.writer.setBarcode(text))
                                            clear()
                                        else
                                            selectAll()
                                    }
                                }
                                Button {
                                    text: qsTr("Use")
                                    enabled: writerBarcode.text.trim().length > 0
                                    onClicked: {
                                        writerBarcode.accepted()
                                        writerBarcode.forceActiveFocus()
                                    }
                                }
                            }
                            Label {
                                objectName: "writerProblem"
                                Layout.fillWidth: true
                                visible: text.length > 0
                                text: win.writer.problem
                                color: win.dangerColor
                                wrapMode: Text.Wrap
                            }
                            Rectangle {
                                id: writerCard
                                objectName: "writerCard"
                                Layout.fillWidth: true
                                Layout.topMargin: 6
                                implicitHeight: writerCardContent.implicitHeight + 32
                                radius: 4
                                readonly property var last: win.writer.lastResult
                                readonly property bool waiting: win.writer.barcode.length > 0
                                readonly property bool several: backend.fieldCount > 1
                                readonly property bool occupied: win.writer.occupied.uid !== undefined && backend.fieldCount === 1
                                                                 && backend.phase === "idle"
                                readonly property bool onReader: !waiting && win.tagPresent && win.writer.onReader.uid !== undefined
                                // The last result, while its tag is still on the reader or no other tag is.
                                readonly property bool showResult: !waiting && !onReader && last.outcome !== undefined
                                                                   && backend.phase === "idle"
                                readonly property bool failedHere: waiting && win.tagPresent && last.outcome === "failed"
                                                                   && last.itemId === win.writer.barcode && backend.phase === "idle"
                                readonly property string mode: backend.phase !== "idle" ? "busy"
                                    : backend.readerState !== "ready" ? "reader"
                                    : several ? "several"
                                    : occupied ? "occupied"
                                    : failedHere ? "failed"
                                    : waiting ? (win.tagPresent && last.outcome !== undefined ? "lift" : "place")
                                    : onReader ? "onreader"
                                    : showResult ? "result" : "start"
                                readonly property color tint: mode === "result" && win.tagPresent ? win.writerColor(last.outcome)
                                    : mode === "failed" ? win.dangerColor
                                    : mode === "occupied" || mode === "several" ? win.warningColor : win.gridColor
                                readonly property bool tinted: tint !== win.gridColor
                                color: tinted ? Qt.alpha(tint, win.colors.light ? 0.08 : 0.1) : win.tableHeaderColor
                                border.color: tint
                                border.width: tinted ? 2 : 1

                                function headline() {
                                    switch (mode) {
                                    case "busy": return backend.phase === "writing" ? qsTr("Writing the tag…") : qsTr("Reading tag…")
                                    case "reader":
                                        if (backend.readerState === "trouble")
                                            return qsTr("The reader can't look for tags")
                                        return backend.running ? qsTr("Waiting for the reader") : qsTr("Reading is paused")
                                    case "several": return qsTr("More than one tag on the reader")
                                    case "occupied": return qsTr("This tag already holds data")
                                    case "failed": return qsTr("Writing failed")
                                    case "lift": return qsTr("Take the last item off the reader")
                                    case "place": return qsTr("Place the item's tag on the reader")
                                    case "onreader": return qsTr("Scan the barcode for this tag")
                                    case "result":
                                        if (!win.tagPresent)
                                            return qsTr("Scan the next barcode")
                                        switch (last.outcome) {
                                        case "written": return qsTr("Written")
                                        case "already": return qsTr("Already on the tag")
                                        default: return qsTr("Writing failed")
                                        }
                                    default: return qsTr("Scan the item's barcode")
                                    }
                                }

                                ColumnLayout {
                                    id: writerCardContent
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
                                            objectName: "writerHeadline"
                                            Layout.fillWidth: true
                                            text: writerCard.headline()
                                            font.pixelSize: 19
                                            font.bold: true
                                            wrapMode: Text.Wrap
                                            color: writerCard.tinted ? writerCard.tint : win.foregroundColor
                                        }
                                    }
                                    Caption {
                                        Layout.fillWidth: true
                                        visible: writerCard.mode === "start"
                                        text: qsTr("Scan or type the barcode of the item you're tagging, then place its tag on the reader. The barcode is written as ISO 28560-2, once, to that one tag.")
                                    }
                                    Caption {
                                        Layout.fillWidth: true
                                        visible: writerCard.mode === "several"
                                        text: qsTr("Take all but one off: Tag Writer only writes when a single tag is on the reader, so the barcode can't go on the wrong one.")
                                    }
                                    Caption {
                                        Layout.fillWidth: true
                                        visible: writerCard.mode === "lift"
                                        text: qsTr("Its tag is done. Place the next item's tag on the reader when the last one is off.")
                                    }

                                    // The barcode waiting for a tag, and what Koha says about it.
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        visible: writerCard.waiting
                                        spacing: 4
                                        RowLayout {
                                            Layout.fillWidth: true
                                            Label {
                                                objectName: "writerNextBarcode"
                                                Layout.fillWidth: true
                                                text: win.writer.barcode
                                                font.pixelSize: 22
                                                font.bold: true
                                                font.family: "monospace"
                                                elide: Text.ElideRight
                                                Accessible.name: qsTr("Next barcode %1").arg(text)
                                            }
                                            Button {
                                                objectName: "cancelBarcode"
                                                text: qsTr("Cancel")
                                                enabled: backend.phase !== "writing"
                                                ToolTip.visible: hovered
                                                ToolTip.delay: 600
                                                ToolTip.text: qsTr("Don't write this barcode")
                                                onClicked: {
                                                    win.writer.cancelBarcode()
                                                    writerBarcode.forceActiveFocus()
                                                }
                                            }
                                        }
                                        Caption {
                                            Layout.fillWidth: true
                                            visible: win.writer.lookup.state === "looking"
                                            text: qsTr("Looking it up in Koha…")
                                        }
                                        Label {
                                            objectName: "writerTitle"
                                            Layout.fillWidth: true
                                            visible: win.writer.lookup.state === "found"
                                            text: win.writer.lookup.title || qsTr("(no title)")
                                            font.bold: true
                                            wrapMode: Text.Wrap
                                            maximumLineCount: 3
                                            elide: Text.ElideRight
                                        }
                                        Caption {
                                            Layout.fillWidth: true
                                            visible: win.writer.lookup.state === "found"
                                            text: [win.writer.lookup.author, win.writer.lookup.callNumber, win.writer.lookup.library]
                                                  .filter(part => part && part.length > 0).join(" · ")
                                        }
                                        Label {
                                            Layout.fillWidth: true
                                            visible: text.length > 0
                                            color: win.warningColor
                                            wrapMode: Text.Wrap
                                            text: {
                                                const lookup = win.writer.lookup
                                                switch (lookup.state) {
                                                case "found":
                                                    if (lookup.count > 1)
                                                        return qsTr("Koha has %1 items with this barcode.").arg(lookup.count)
                                                    return lookup.status ? qsTr("Koha has it as %1.").arg(lookup.status) : ""
                                                case "missing": return qsTr("Koha has no item with this barcode. Check it; it's still written if you place a tag.")
                                                case "failed": return qsTr("Couldn't look it up in Koha: %1").arg(lookup.message)
                                                default: return ""
                                                }
                                            }
                                        }
                                        Caption {
                                            Layout.fillWidth: true
                                            visible: win.writer.lookup.state === "off"
                                            text: qsTr("Koha isn't set up (Settings → Koha), so the barcode can't be looked up.")
                                        }
                                        RowLayout {
                                            Layout.fillWidth: true
                                            visible: win.writer.lookup.state === "signedOut"
                                            spacing: 8
                                            Caption {
                                                Layout.fillWidth: true
                                                text: qsTr("Sign in to Koha to look the barcode up. It's still written if you place a tag.")
                                            }
                                            Button { text: qsTr("Sign in…"); onClicked: signInDialog.start() }
                                        }
                                    }

                                    // A tag that holds other data: written only when asked.
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        Layout.topMargin: 4
                                        visible: writerCard.mode === "occupied"
                                        spacing: 6
                                        Label {
                                            objectName: "writerOccupied"
                                            Layout.fillWidth: true
                                            text: win.writer.occupied.message || ""
                                            wrapMode: Text.Wrap
                                        }
                                        RowLayout {
                                            Layout.fillWidth: true
                                            spacing: 10
                                            PrimaryButton {
                                                objectName: "overwriteTag"
                                                text: qsTr("Overwrite")
                                                onClicked: {
                                                    win.writer.overwrite()
                                                    writerBarcode.forceActiveFocus()
                                                }
                                            }
                                            Caption {
                                                Layout.fillWidth: true
                                                text: qsTr("or lift the tag to keep it")
                                            }
                                        }
                                    }

                                    // What the tag on the reader holds, while no barcode waits.
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        visible: writerCard.mode === "onreader"
                                        spacing: 6
                                        Flow {
                                            Layout.fillWidth: true
                                            spacing: 6
                                            Chip {
                                                text: win.writer.onReader.fromName || ""
                                                tint: win.formatColor(win.writer.onReader.from)
                                            }
                                        }
                                        Label {
                                            Layout.fillWidth: true
                                            text: win.writer.onReader.message || ""
                                            wrapMode: Text.Wrap
                                        }
                                    }

                                    // The last tag written (or tried).
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        visible: writerCard.mode === "result" || writerCard.mode === "failed"
                                        spacing: 6
                                        Caption {
                                            Layout.fillWidth: true
                                            visible: writerCard.mode === "result" && !win.tagPresent
                                            text: qsTr("Last item")
                                        }
                                        Label {
                                            objectName: "writerItemId"
                                            Layout.fillWidth: true
                                            visible: writerCard.mode === "result"
                                            text: writerCard.last.itemId || ""
                                            font.pixelSize: 26
                                            font.bold: true
                                            font.family: "monospace"
                                            elide: Text.ElideRight
                                        }
                                        Label {
                                            Layout.fillWidth: true
                                            visible: writerCard.mode === "result" && text.length > 0
                                            text: writerCard.last.title || ""
                                            font.bold: true
                                            wrapMode: Text.Wrap
                                            maximumLineCount: 2
                                            elide: Text.ElideRight
                                        }
                                        Flow {
                                            Layout.fillWidth: true
                                            spacing: 6
                                            Chip {
                                                text: writerCard.last.fromName || ""
                                                tint: win.formatColor(writerCard.last.from)
                                            }
                                            Label {
                                                visible: writerCard.last.outcome === "written"
                                                text: "→"
                                                color: win.secondaryColor
                                                topPadding: 2
                                            }
                                            Chip {
                                                visible: writerCard.last.outcome === "written"
                                                text: qsTr("ISO 28560-2")
                                                tint: win.selectionColor
                                            }
                                            Chip {
                                                visible: writerCard.last.outcome !== "written"
                                                text: win.writerLabel(writerCard.last.outcome)
                                                tint: win.writerColor(writerCard.last.outcome)
                                            }
                                        }
                                        Label {
                                            objectName: "writerMessage"
                                            Layout.fillWidth: true
                                            text: writerCard.last.message || ""
                                            wrapMode: Text.Wrap
                                        }
                                        Caption {
                                            Layout.fillWidth: true
                                            text: qsTr("UID %1").arg(writerCard.last.uid || "")
                                            font.family: "monospace"
                                        }
                                    }
                                }
                            }

                            Item { Layout.fillHeight: true }

                            RowLayout {
                                Layout.fillWidth: true
                                OutlinedCheckBox {
                                    objectName: "writerLookup"
                                    Layout.fillWidth: true
                                    text: qsTr("Look up items in Koha")
                                    checked: backend.settings.writerLookup === true
                                    onToggled: {
                                        backend.setWriterLookup(checked)
                                        writerBarcode.forceActiveFocus()
                                    }
                                    ToolTip.visible: hovered
                                    ToolTip.delay: 600
                                    ToolTip.text: qsTr("Show each barcode's title and call number from Koha before it's written. Leave it off when items are tagged before they're catalogued.")
                                }
                                Button {
                                    text: backend.running ? qsTr("Pause reading") : qsTr("Resume reading")
                                    onClicked: backend.running ? backend.stop() : backend.start()
                                }
                            }

                            Rectangle {
                                objectName: "writerSimulatorPanel"
                                visible: backend.simulator
                                Layout.fillWidth: true
                                Layout.topMargin: 6
                                implicitHeight: writerSimulatorContent.implicitHeight + 24
                                radius: 4
                                color: "transparent"
                                border.color: Qt.alpha(win.warningColor, 0.6)
                                ColumnLayout {
                                    id: writerSimulatorContent
                                    anchors.fill: parent
                                    anchors.margins: 12
                                    spacing: 6
                                    Label { text: qsTr("Simulated reader"); font.bold: true; color: win.warningColor }
                                    Caption {
                                        Layout.fillWidth: true
                                        text: qsTr("Tags and barcodes (Ctrl+1 to Ctrl+5):")
                                    }
                                    GridLayout {
                                        Layout.fillWidth: true
                                        columns: 3
                                        columnSpacing: 6
                                        rowSpacing: 6
                                        SimulateButton { kind: "blank"; text: qsTr("Blank tag") }
                                        SimulateButton { kind: "iso"; text: qsTr("ISO tag") }
                                        SimulateButton { kind: "itg16"; text: qsTr("ITG 16") }
                                        SimulateButton { kind: "locked"; text: qsTr("Locked tag") }
                                        Button {
                                            objectName: "demoBarcode"
                                            Layout.fillWidth: true
                                            text: qsTr("Barcode")
                                            ToolTip.visible: hovered
                                            ToolTip.delay: 600
                                            ToolTip.text: qsTr("A made-up barcode, as if scanned (Ctrl+5)")
                                            onClicked: win.demoBarcode()
                                        }
                                        Button {
                                            Layout.fillWidth: true
                                            text: qsTr("Take off")
                                            enabled: win.tagPresent
                                            ToolTip.visible: hovered
                                            ToolTip.delay: 600
                                            ToolTip.text: qsTr("Take the tags off the reader (Ctrl+0)")
                                            onClicked: win.simulate("clear")
                                        }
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
                                        {key: "written", label: qsTr("Written")},
                                        {key: "already", label: qsTr("Already on tag")},
                                        {key: "failed", label: qsTr("Failed")}
                                    ]
                                    delegate: Chip {
                                        required property var modelData
                                        objectName: "writerCount-" + modelData.key
                                        tint: win.writerColor(modelData.key)
                                        text: modelData.label + "  " + (win.writer.counts[modelData.key] || 0)
                                    }
                                }
                            }
                            Caption {
                                Layout.fillWidth: true
                                text: qsTr("Every result is also saved to tag-writer-log.csv in the data folder.")
                                ToolTip.visible: writerLogHover.hovered
                                ToolTip.text: win.writer.logFile
                                HoverHandler { id: writerLogHover }
                            }

                            ListView {
                                id: writerList
                                objectName: "writerList"
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                clip: true
                                model: win.writer.results
                                readonly property real formatWidth: 130
                                readonly property real resultWidth: Math.max(220, (width - 12) * 0.42)
                                ScrollBar.vertical: ScrollBar {}
                                headerPositioning: ListView.OverlayHeader
                                header: GridRow {
                                    z: 2
                                    heading: true
                                    width: writerList.width - 12
                                    implicitHeight: 36
                                    visible: writerList.count > 0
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
                                        CellColumn {
                                            columnWidth: writerList.formatWidth
                                            Label { text: qsTr("Was"); color: win.secondaryColor; font.bold: true }
                                        }
                                        GridDivider {}
                                        CellColumn {
                                            columnWidth: writerList.resultWidth
                                            Label { text: qsTr("Result"); color: win.secondaryColor; font.bold: true }
                                        }
                                    }
                                }
                                delegate: GridRow {
                                    id: writerRow
                                    required property var modelData
                                    required property int index
                                    alternate: index % 2 !== 0
                                    width: ListView.view.width - 12
                                    height: Math.max(56, Math.max(writerItemColumn.implicitHeight, writerResultColumn.implicitHeight) + 16)
                                    RowLayout {
                                        anchors.fill: parent
                                        spacing: 0
                                        ColumnLayout {
                                            id: writerItemColumn
                                            Layout.fillWidth: true
                                            Layout.preferredWidth: 1
                                            Layout.leftMargin: 12
                                            Layout.rightMargin: 12
                                            spacing: 2
                                            Label {
                                                Layout.fillWidth: true
                                                text: writerRow.modelData.itemId
                                                font.bold: true
                                                font.family: "monospace"
                                                elide: Text.ElideRight
                                            }
                                            Label {
                                                Layout.fillWidth: true
                                                visible: text.length > 0
                                                text: writerRow.modelData.title || ""
                                                elide: Text.ElideRight
                                            }
                                            Caption {
                                                Layout.fillWidth: true
                                                text: qsTr("%1 · UID %2").arg(win.timeOf(writerRow.modelData.time)).arg(writerRow.modelData.uid)
                                                elide: Text.ElideRight
                                                wrapMode: Text.NoWrap
                                            }
                                        }
                                        GridDivider {}
                                        CellColumn {
                                            columnWidth: writerList.formatWidth
                                            Label {
                                                Layout.fillWidth: true
                                                text: writerRow.modelData.fromName
                                                color: win.formatColor(writerRow.modelData.from)
                                                elide: Text.ElideRight
                                            }
                                        }
                                        GridDivider {}
                                        CellColumn {
                                            id: writerResultColumn
                                            columnWidth: writerList.resultWidth
                                            Label {
                                                text: win.writerLabel(writerRow.modelData.outcome)
                                                color: win.writerColor(writerRow.modelData.outcome)
                                                font.bold: true
                                            }
                                            Caption {
                                                Layout.fillWidth: true
                                                text: writerRow.modelData.message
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
                                    visible: writerList.count === 0
                                    text: qsTr("Each tag written is listed here with its barcode and what the tag held before.")
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                Button {
                                    objectName: "saveWriterResults"
                                    text: qsTr("Save results…")
                                    enabled: writerList.count > 0
                                    onClicked: saveWriterResultsDialog.open()
                                }
                                Button {
                                    text: qsTr("Clear")
                                    enabled: writerList.count > 0
                                    onClicked: clearDialog.open()
                                }
                                Caption {
                                    Layout.fillWidth: true
                                    text: win.writer.status
                                    elide: Text.ElideRight
                                    wrapMode: Text.NoWrap
                                }
                                Button {
                                    text: qsTr("Open data folder")
                                    onClicked: backend.openDataFolder()
                                }
                            }
                        }
                    }
                }

                // ---- Staff Circ ---------------------------------------------------
                RowLayout {
                    id: staffCircPage
                    objectName: "staffCircPage"
                    spacing: 18

                    Panel {
                        Layout.preferredWidth: 360
                        Layout.fillHeight: true
                        ColumnLayout {
                            anchors.fill: parent
                            anchors.margins: 20
                            spacing: 10

                            ReaderStatus { Layout.fillWidth: true }

                            // Koha's side: whether the plugin has found STACKS.
                            Rectangle {
                                id: circCard
                                objectName: "circCard"
                                Layout.fillWidth: true
                                Layout.topMargin: 6
                                implicitHeight: circCardContent.implicitHeight + 32
                                radius: 4
                                readonly property string mode: win.circ.kohaState === "off" ? "off"
                                    : win.circ.askingSite.length > 0 ? "ask"
                                    : win.circ.kohaState === "connected" ? "connected" : "waiting"
                                readonly property color tint: mode === "off" ? win.dangerColor
                                    : mode === "ask" ? win.warningColor
                                    : mode === "connected" ? win.successColor : win.gridColor
                                readonly property bool tinted: tint !== win.gridColor
                                // Sites allowed in Staff Circ, besides the one in Settings → Koha.
                                readonly property bool forgettable: win.circ.sites.length > (win.circ.kohaSettingsSite.length > 0 ? 1 : 0)
                                color: tinted ? Qt.alpha(tint, win.colors.light ? 0.08 : 0.1) : win.tableHeaderColor
                                border.color: tint
                                border.width: tinted ? 2 : 1

                                ColumnLayout {
                                    id: circCardContent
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
                                            objectName: "circHeadline"
                                            Layout.fillWidth: true
                                            text: circCard.mode === "off" ? qsTr("Koha can't reach STACKS")
                                                : circCard.mode === "ask" ? qsTr("A web page asks for the reader")
                                                : circCard.mode === "connected" ? qsTr("Koha is using the reader")
                                                : qsTr("Waiting for Koha")
                                            font.pixelSize: 19
                                            font.bold: true
                                            wrapMode: Text.Wrap
                                            color: circCard.tinted ? circCard.tint : win.foregroundColor
                                        }
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        visible: circCard.mode === "off"
                                        text: win.circ.problem
                                        wrapMode: Text.Wrap
                                    }
                                    Label {
                                        objectName: "circAskingSite"
                                        Layout.fillWidth: true
                                        visible: circCard.mode === "ask"
                                        text: win.circ.askingSite
                                        font.bold: true
                                        wrapMode: Text.WrapAnywhere
                                    }
                                    Caption {
                                        Layout.fillWidth: true
                                        visible: circCard.mode === "ask"
                                        text: qsTr("Allow it only if it's your Koha staff interface, then reload the page in Koha. An allowed site sees the items on the reader and turns their security on and off.")
                                    }
                                    RowLayout {
                                        visible: circCard.mode === "ask"
                                        spacing: 10
                                        PrimaryButton {
                                            objectName: "allowSite"
                                            text: qsTr("Allow")
                                            onClicked: win.circ.allowSite()
                                        }
                                        Button {
                                            text: qsTr("Refuse")
                                            onClicked: win.circ.refuseSite()
                                        }
                                    }
                                    Caption {
                                        objectName: "circSite"
                                        Layout.fillWidth: true
                                        visible: circCard.mode === "connected"
                                        text: win.circ.kohaSite.length > 0 ? win.circ.kohaSite : qsTr("A program on this computer")
                                        wrapMode: Text.WrapAnywhere
                                    }
                                    Caption {
                                        Layout.fillWidth: true
                                        visible: circCard.mode === "connected"
                                        text: qsTr("Check items in and out in Koha as usual.")
                                    }
                                    Caption {
                                        Layout.fillWidth: true
                                        visible: circCard.mode === "waiting"
                                        text: qsTr("Open Check out or Check in in Koha, or reload it: Koha's RFID plugin looks for the reader as the page loads.")
                                    }
                                    RowLayout {
                                        Layout.fillWidth: true
                                        visible: circCard.mode === "waiting"
                                        Caption {
                                            Layout.fillWidth: true
                                            text: win.circ.sites.length > 0 ? qsTr("Allowed: %1").arg(win.circ.sites.join(", "))
                                                                           : qsTr("STACKS asks before a site can use the reader.")
                                        }
                                        Button {
                                            visible: circCard.forgettable
                                            text: qsTr("Forget")
                                            ToolTip.visible: hovered
                                            ToolTip.delay: 600
                                            ToolTip.text: qsTr("Ask again before these sites use the reader (the Koha staff address in Settings → Koha stays allowed)")
                                            onClicked: win.circ.forgetSites()
                                        }
                                    }
                                }
                            }

                            Button {
                                objectName: "manualToggle"
                                Layout.fillWidth: true
                                Layout.topMargin: 4
                                text: qsTr("Manual security toggle")
                                enabled: win.circ.kohaState !== "closed"
                                ToolTip.visible: hovered
                                ToolTip.delay: 600
                                ToolTip.text: qsTr("Turn security on or off without checking anything in or out: Koha can't see the reader while it's open")
                                onClicked: manualDialog.open()
                            }

                            Item { Layout.fillHeight: true }

                            RowLayout {
                                Layout.fillWidth: true
                                OutlinedCheckBox {
                                    objectName: "circRetag"
                                    Layout.fillWidth: true
                                    text: qsTr("Rewrite older tags")
                                    checked: backend.settings.circRetag === true
                                    onToggled: backend.setCircRetag(checked)
                                    ToolTip.visible: hovered
                                    ToolTip.delay: 600
                                    ToolTip.text: qsTr("Rewrite ITG 16, Tech Logic, 3M, Danish and plain-text tags as ISO 28560-2 as soon as they're read, before Koha checks them in or out. Their security stays as it was.")
                                }
                                Button {
                                    text: backend.running ? qsTr("Pause reading") : qsTr("Resume reading")
                                    onClicked: backend.running ? backend.stop() : backend.start()
                                }
                            }

                            Rectangle {
                                objectName: "circSimulatorPanel"
                                visible: backend.simulator
                                Layout.fillWidth: true
                                Layout.topMargin: 6
                                implicitHeight: circSimulatorContent.implicitHeight + 24
                                radius: 4
                                color: "transparent"
                                border.color: Qt.alpha(win.warningColor, 0.6)
                                ColumnLayout {
                                    id: circSimulatorContent
                                    anchors.fill: parent
                                    anchors.margins: 12
                                    spacing: 6
                                    Label {
                                        Layout.fillWidth: true
                                        text: qsTr("Simulated reader and Koha (Ctrl+1 to Ctrl+5)")
                                        font.bold: true
                                        color: win.warningColor
                                        elide: Text.ElideRight
                                    }
                                    GridLayout {
                                        Layout.fillWidth: true
                                        columns: 3
                                        columnSpacing: 6
                                        rowSpacing: 6
                                        SimulateButton { kind: "iso"; text: qsTr("ISO tag") }
                                        SimulateButton { kind: "itg16"; text: qsTr("ITG 16") }
                                        SimulateButton { kind: "3m"; text: qsTr("3M tag") }
                                        Button {
                                            objectName: "simulateCheckOut"
                                            Layout.fillWidth: true
                                            text: qsTr("Check out")
                                            enabled: win.circ.items.length > 0
                                            onClicked: win.circ.simulateKoha(false)
                                        }
                                        Button {
                                            objectName: "simulateCheckIn"
                                            Layout.fillWidth: true
                                            text: qsTr("Check in")
                                            enabled: win.circ.items.length > 0
                                            onClicked: win.circ.simulateKoha(true)
                                        }
                                        Button {
                                            Layout.fillWidth: true
                                            text: qsTr("Take off")
                                            enabled: win.tagPresent
                                            ToolTip.visible: hovered
                                            ToolTip.delay: 600
                                            ToolTip.text: qsTr("Take the tags off the reader (Ctrl+0)")
                                            onClicked: win.simulate("clear")
                                        }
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
                                Heading {
                                    Layout.fillWidth: true
                                    text: qsTr("On the reader")
                                }
                                Caption {
                                    visible: circItems.count > 0
                                    text: qsTr("%n item(s)", "", circItems.count)
                                }
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                visible: !win.circ.kohaChecks
                                spacing: 8
                                Caption {
                                    Layout.fillWidth: true
                                    text: win.koha.state === "none"
                                        ? qsTr("To see whether Koha checked each item out or in, enter your Koha staff address in Settings → Koha, then sign in.")
                                        : qsTr("To see whether Koha checked each item out or in, sign in to Koha here too.")
                                }
                                Button {
                                    objectName: "circSignIn"
                                    visible: win.koha.state !== "none"
                                    text: qsTr("Sign in…")
                                    onClicked: signInDialog.start()
                                }
                            }

                            ListView {
                                id: circItems
                                objectName: "circItems"
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                clip: true
                                spacing: 6
                                model: win.circ.items
                                ScrollBar.vertical: ScrollBar {}
                                delegate: Rectangle {
                                    id: circRow
                                    required property var modelData
                                    readonly property var item: modelData
                                    readonly property bool hasItem: (item.itemId || "").length > 0
                                    readonly property bool failed: item.actionOutcome === "failed"
                                    readonly property bool alarming: failed || item.koha === "notOut" || item.koha === "unknown"
                                    width: ListView.view.width - 12
                                    implicitHeight: circRowContent.implicitHeight + 18
                                    radius: 4
                                    color: win.tableHeaderColor
                                    border.color: alarming ? Qt.alpha(win.dangerColor, 0.7) : "transparent"
                                    ColumnLayout {
                                        id: circRowContent
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        anchors.verticalCenter: parent.verticalCenter
                                        anchors.leftMargin: 12
                                        anchors.rightMargin: 12
                                        spacing: 4
                                        RowLayout {
                                            Layout.fillWidth: true
                                            spacing: 8
                                            Label {
                                                Layout.fillWidth: true
                                                text: circRow.hasItem ? circRow.item.itemId : qsTr("No item ID")
                                                font.bold: true
                                                font.family: circRow.hasItem ? "monospace" : Qt.application.font.family
                                                color: circRow.hasItem ? win.foregroundColor : win.secondaryColor
                                                elide: Text.ElideRight
                                            }
                                            Chip {
                                                objectName: "circKoha"
                                                visible: text.length > 0
                                                text: circRow.item.kohaText || ""
                                                tint: win.kohaColor(circRow.item.koha)
                                            }
                                            Chip {
                                                visible: circRow.hasItem
                                                text: circRow.item.mixed ? qsTr("Security partly on")
                                                    : circRow.item.secured ? qsTr("Security on") : qsTr("Security off")
                                                tint: circRow.item.mixed ? win.warningColor
                                                    : circRow.item.secured ? win.successColor : win.selectionColor
                                            }
                                        }
                                        Caption {
                                            Layout.fillWidth: true
                                            readonly property string outcome: circRow.item.outcome || ""
                                            text: [circRow.item.formatName || "",
                                                   outcome === "converted" ? qsTr("was %1").arg(circRow.item.fromName) : "",
                                                   outcome === "unconverted" || outcome === "unreadable" ? (circRow.item.message || "") : "",
                                                   circRow.item.tags > 1 ? qsTr("%n tags", "", circRow.item.tags) : "",
                                                   circRow.item.afi ? qsTr("AFI %1").arg(circRow.item.afi) : "",
                                                   circRow.item.action === "manual" ? qsTr("security changed by hand") : "",
                                                   circRow.item.held && !win.circ.manual ? qsTr("hidden from Koha until it's lifted off") : ""]
                                                  .filter(part => part.length > 0).join(" · ")
                                            color: outcome === "unconverted" ? win.warningColor
                                                 : outcome === "converted" ? win.infoColor : win.secondaryColor
                                        }
                                        Caption {
                                            Layout.fillWidth: true
                                            visible: text.length > 0
                                            text: circRow.failed ? (circRow.item.actionMessage || "") : (circRow.item.kohaMessage || "")
                                            color: circRow.failed ? win.dangerColor : win.warningColor
                                        }
                                    }
                                }
                                Caption {
                                    anchors.centerIn: parent
                                    width: Math.min(parent.width - 40, 420)
                                    horizontalAlignment: Text.AlignHCenter
                                    visible: circItems.count === 0
                                    text: backend.running ? qsTr("Place items on the reader. Each one is listed here with its security, and whether Koha checked it out or in.")
                                                          : qsTr("Reading is paused.")
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                Caption {
                                    objectName: "circStatus"
                                    Layout.fillWidth: true
                                    text: win.circ.status
                                    elide: Text.ElideRight
                                    wrapMode: Text.NoWrap
                                }
                                Button {
                                    text: qsTr("Open data folder")
                                    onClicked: backend.openDataFolder()
                                }
                            }
                        }
                    }
                }

                // ---- Spine Labels -------------------------------------------------
                SpineLabels {
                    id: labelsPage
                    objectName: "labelsPage"
                    app: win
                }

                // ---- Kiosk Stats --------------------------------------------------
                KioskStats {
                    id: statsPage
                    app: win
                }
            }

            // ---- Status bar, as at the foot of Word or Excel ----------------------
            Rectangle {
                objectName: "statusBar"
                visible: win.onTool
                Layout.fillWidth: true
                implicitHeight: 26
                color: win.backgroundColor
                Rectangle { width: parent.width; height: 1; color: win.gridColor }
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 14
                    anchors.rightMargin: 14
                    spacing: 18
                    RowLayout {
                        visible: backend.usesReader
                        spacing: 6
                        Rectangle {
                            Layout.preferredWidth: 8
                            Layout.preferredHeight: 8
                            radius: 4
                            color: win.readerColor()
                        }
                        Label {
                            objectName: "statusReader"
                            text: win.readerHeadline()
                            font.pixelSize: 12
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        text: backend.page === "labels" ? labelsPage.statusText : backend.status
                        font.pixelSize: 12
                        color: win.secondaryColor
                        elide: Text.ElideRight
                    }
                    Label {
                        visible: backend.simulator && backend.usesReader
                        text: qsTr("Simulated reader")
                        font.pixelSize: 12
                        color: win.warningColor
                    }
                    Label {
                        text: qsTr("STACKS %1").arg(backend.version)
                        font.pixelSize: 12
                        color: win.secondaryColor
                    }
                }
            }
        }
    }

    FileDialog {
        id: saveWriterResultsDialog
        title: qsTr("Save results")
        fileMode: FileDialog.SaveFile
        defaultSuffix: "csv"
        nameFilters: [qsTr("CSV files (*.csv)")]
        onAccepted: win.writer.exportResults(selectedFile)
    }

    FileDialog {
        id: saveInspectionsDialog
        title: qsTr("Save the tags read")
        fileMode: FileDialog.SaveFile
        defaultSuffix: "txt"
        nameFilters: [qsTr("Text files (*.txt)")]
        onAccepted: backend.saveInspections(selectedFile)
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
        id: exportListDialog
        property string list
        function start(name) {
            list = name
            title = qsTr("Export the %1 list").arg(win.listLabel(name).toLowerCase())
            selectedFile = currentFolder + "/" + win.pageInv.suggestedFileName(name)
            open()
        }
        fileMode: FileDialog.SaveFile
        defaultSuffix: "csv"
        nameFilters: [qsTr("CSV files (*.csv)")]
        currentFolder: StandardPaths.writableLocation(StandardPaths.DocumentsLocation)
        onAccepted: win.pageInv.exportList(list, selectedFile)
    }

    FolderDialog {
        id: exportAllDialog
        // End the inventory once the reports are saved.
        property bool thenEnd: false
        function start(end) {
            thenEnd = end
            open()
        }
        title: qsTr("Choose a folder for the reports")
        currentFolder: StandardPaths.writableLocation(StandardPaths.DocumentsLocation)
        onAccepted: {
            if (win.pageInv.exportAll(selectedFolder) && thenEnd)
                win.pageInv.discard()
        }
    }

    FileDialog {
        id: soundDialog
        property string key
        title: qsTr("Choose a WAV sound")
        fileMode: FileDialog.OpenFile
        nameFilters: [qsTr("WAV sounds (*.wav)")]
        onAccepted: soundEditor[key] = backend.urlToPath(selectedFile)
    }

    // ---- New inventory ------------------------------------------------------
    EditorDialog {
        id: pullDialog
        objectName: "pullDialog"
        title: target && target.shelfOrder ? qsTr("New shelf order report") : qsTr("New inventory")
        // backend.inventory or backend.shelf
        property var target: backend.inventory
        width: Math.min(win.width - 36, 620)
        height: Math.min(win.height - 36, 660)
        property string library: ""
        property var locationCodes: [""]
        readonly property var options: pullDialog.target.options
        readonly property bool loading: pullDialog.target.optionsState === "loading"

        function start(inventory) {
            target = inventory
            const last = pullDialog.target.lastScope
            library = last.library || ""
            locationCodes = last.locations && last.locations.length > 0 ? last.locations.slice() : [""]
            matchBox.currentIndex = last.byHoldingLibrary ? 1 : 0
            callFrom.text = last.callNumberFrom || ""
            callTo.text = last.callNumberTo || ""
            pullForm.pendingCollection = last.collection || ""
            pullForm.pendingItemType = last.itemType || ""
            pullForm.reselect()
            pullDialog.target.loadOptions(library, pullDialog.target.optionsState === "ready")
            open()
        }

        function withAny(list, label) {
            return [{id: "", name: label}].concat(list || [])
        }

        function nameOf(list, id) {
            const found = (list || []).find(entry => entry.id === id)
            return found ? found.name : id
        }

        function scope() {
            const codes = locationCodes.filter((code, i) => code !== "" && locationCodes.indexOf(code) === i)
            return {
                library: library,
                libraryName: nameOf(options.libraries, library),
                byHoldingLibrary: matchBox.currentIndex === 1,
                locations: codes,
                locationNames: codes.map(code => nameOf(options.locations, code)),
                collection: collectionBox.currentValue || "",
                collectionName: collectionBox.currentValue ? collectionBox.currentText : "",
                itemType: itemTypeBox.currentValue || "",
                itemTypeName: itemTypeBox.currentValue ? itemTypeBox.currentText : "",
                callNumberFrom: callFrom.text,
                callNumberTo: callTo.text
            }
        }

        contentItem: ScrollView {
            contentWidth: availableWidth
            clip: true
            ColumnLayout {
                id: pullForm
                width: parent.width
                spacing: 10
                property string pendingCollection
                property string pendingItemType

                function reselect() {
                    libraryBox.currentIndex = libraryBox.indexOfValue(pullDialog.library)
                    collectionBox.currentIndex = Math.max(0, collectionBox.indexOfValue(pendingCollection))
                    itemTypeBox.currentIndex = Math.max(0, itemTypeBox.indexOfValue(pendingItemType))
                }

                Connections {
                    target: pullDialog.target
                    // After the boxes have their new lists.
                    function onOptionsChanged() { Qt.callLater(pullForm.reselect) }
                }

                Label {
                    Layout.fillWidth: true
                    visible: pullDialog.target.state === "ready"
                    text: pullDialog.target.shelfOrder
                        ? qsTr("This replaces the current report and its sweep (%1 scanned). Export the lists first if you need them.").arg(win.number(pullDialog.target.counts.scans))
                        : qsTr("This ends the current inventory (%1 scanned). Save its reports first if you need them; STACKS keeps its files as the previous inventory.").arg(win.number(pullDialog.target.counts.scans))
                    color: win.warningColor
                    wrapMode: Text.Wrap
                }
                Caption {
                    Layout.fillWidth: true
                    text: pullDialog.target.shelfOrder
                        ? qsTr("Choose the shelves you're putting in order. STACKS pulls their items and call numbers from Koha once, then checks each scan's place along the shelf.")
                        : qsTr("Choose what you're checking. STACKS pulls those items from Koha once, with their status, and checks every scan against that list.")
                }
                RowLayout {
                    visible: pullDialog.loading
                    BusyIndicator { running: visible; Layout.preferredWidth: 24; Layout.preferredHeight: 24 }
                    Caption { text: qsTr("Getting libraries and shelving locations from Koha…") }
                }
                RowLayout {
                    Layout.fillWidth: true
                    visible: pullDialog.target.optionsState === "failed"
                    Label {
                        Layout.fillWidth: true
                        text: pullDialog.target.optionsMessage
                        color: win.dangerColor
                        wrapMode: Text.Wrap
                    }
                    Button { text: qsTr("Try again"); onClicked: win.withKoha(() => pullDialog.target.loadOptions(pullDialog.library)) }
                }
                GridLayout {
                    columns: 2
                    columnSpacing: 12
                    rowSpacing: 8
                    Layout.fillWidth: true

                    Label { text: qsTr("Library") }
                    OutlinedComboBox {
                        id: libraryBox
                        objectName: "libraryBox"
                        Layout.fillWidth: true
                        textRole: "name"
                        valueRole: "id"
                        model: pullDialog.options.libraries || []
                        displayText: currentIndex < 0 ? qsTr("Choose a library") : currentText
                        onActivated: {
                            pullDialog.library = currentValue
                            pullDialog.target.loadOptions(currentValue, true)
                        }
                    }

                    Label { text: qsTr("Items") }
                    OutlinedComboBox {
                        id: matchBox
                        Layout.fillWidth: true
                        model: [qsTr("Owned by this library (home library)"), qsTr("At this library now (current library)")]
                    }

                    Label {
                        Layout.alignment: Qt.AlignTop
                        Layout.topMargin: 8
                        text: qsTr("Shelving location")
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 6
                        Repeater {
                            model: pullDialog.locationCodes.length
                            delegate: RowLayout {
                                id: locationRow
                                required property int index
                                Layout.fillWidth: true
                                OutlinedComboBox {
                                    id: locationBox
                                    objectName: "locationBox" + locationRow.index
                                    Layout.fillWidth: true
                                    textRole: "name"
                                    valueRole: "id"
                                    model: pullDialog.withAny(pullDialog.options.locations, qsTr("Any shelving location"))
                                    function select() { currentIndex = Math.max(0, indexOfValue(pullDialog.locationCodes[locationRow.index])) }
                                    Component.onCompleted: select()
                                    // Once the box has its new list.
                                    onModelChanged: Qt.callLater(select)
                                    Connections {
                                        target: pullDialog
                                        function onLocationCodesChanged() { Qt.callLater(locationBox.select) }
                                    }
                                    onActivated: {
                                        const codes = pullDialog.locationCodes.slice()
                                        codes[locationRow.index] = currentValue
                                        pullDialog.locationCodes = codes
                                    }
                                }
                                ToolButton {
                                    visible: pullDialog.locationCodes.length > 1
                                    text: "✕"
                                    Accessible.name: qsTr("Remove this location")
                                    ToolTip.visible: hovered
                                    ToolTip.text: qsTr("Remove this location")
                                    onClicked: {
                                        const codes = pullDialog.locationCodes.slice()
                                        codes.splice(locationRow.index, 1)
                                        pullDialog.locationCodes = codes
                                    }
                                }
                            }
                        }
                        Button {
                            text: qsTr("Add another location")
                            enabled: pullDialog.locationCodes[pullDialog.locationCodes.length - 1] !== ""
                            onClicked: pullDialog.locationCodes = pullDialog.locationCodes.concat([""])
                        }
                    }

                    Label { text: qsTr("Collection") }
                    OutlinedComboBox {
                        id: collectionBox
                        Layout.fillWidth: true
                        textRole: "name"
                        valueRole: "id"
                        model: pullDialog.withAny(pullDialog.options.collections, qsTr("Any collection"))
                        onActivated: pullForm.pendingCollection = currentValue
                    }

                    Label { text: qsTr("Item type") }
                    OutlinedComboBox {
                        id: itemTypeBox
                        Layout.fillWidth: true
                        textRole: "name"
                        valueRole: "id"
                        model: pullDialog.withAny(pullDialog.options.itemTypes, qsTr("Any item type"))
                        onActivated: pullForm.pendingItemType = currentValue
                    }

                    Label { text: qsTr("Call numbers") }
                    RowLayout {
                        Layout.fillWidth: true
                        OutlinedTextField {
                            id: callFrom
                            Layout.fillWidth: true
                            placeholderText: qsTr("From (optional)")
                            Accessible.name: qsTr("Call numbers from")
                        }
                        Label { text: qsTr("to") }
                        OutlinedTextField {
                            id: callTo
                            Layout.fillWidth: true
                            placeholderText: qsTr("To (optional)")
                            Accessible.name: qsTr("Call numbers to")
                        }
                    }
                }
                Caption {
                    Layout.fillWidth: true
                    text: pullDialog.target.shelfOrder
                        ? qsTr("For a section of the shelves, such as FIC A to FIC C. A call number that starts with the \"to\" value counts as inside it.")
                        : qsTr("For a section of the shelves, such as FIC A to FIC C. A call number that starts with the \"to\" value counts as inside it. Items outside the range aren't expected; if one turns up on these shelves it's listed as a problem.")
                }
                RowLayout {
                    Layout.fillWidth: true
                    Item { Layout.fillWidth: true }
                    Button { text: qsTr("Cancel"); onClicked: pullDialog.close() }
                    PrimaryButton {
                        objectName: "pullReport"
                        text: qsTr("Pull report")
                        enabled: pullDialog.library.length > 0 && !pullDialog.loading
                        onClicked: {
                            pullDialog.target.pull(pullDialog.scope())
                            pullDialog.close()
                        }
                    }
                }
            }
        }
    }

    // Testing the reader, from the ribbon: what it reports, and where the full
    // report was saved.
    EditorDialog {
        id: readerTestDialog
        objectName: "readerTestDialog"
        title: qsTr("Test the reader")
        width: Math.min(win.width - 36, 600)
        function start() {
            backend.testConnection()
            open()
        }
        contentItem: ColumnLayout {
            spacing: 10
            RowLayout {
                spacing: 8
                Rectangle {
                    implicitWidth: 10
                    implicitHeight: 10
                    radius: 5
                    color: win.readerColor()
                }
                Label {
                    Layout.fillWidth: true
                    text: backend.readerText
                    font.weight: Font.DemiBold
                    wrapMode: Text.Wrap
                }
            }
            ScrollView {
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(320, testOutput.implicitHeight + 24)
                contentWidth: availableWidth
                clip: true
                TextArea {
                    id: testOutput
                    objectName: "readerTestResult"
                    text: backend.testResult
                    readOnly: true
                    selectByMouse: true
                    wrapMode: TextEdit.Wrap
                }
            }
            RowLayout {
                Layout.fillWidth: true
                Button { text: qsTr("Test again"); onClicked: backend.testConnection() }
                Button {
                    text: qsTr("Reader settings")
                    onClicked: {
                        readerTestDialog.close()
                        settingsEditor.editOne(win.settingsPages.reader)
                    }
                }
                Item { Layout.fillWidth: true }
                PrimaryButton { text: qsTr("Close"); onClicked: readerTestDialog.close() }
            }
        }
    }

    // ---- Custom theme ---------------------------------------------------------
    // Every colour of a theme, picked one by one. The whole window shows the
    // theme while it's being made; Save writes theme.xml and chooses it.
    EditorDialog {
        id: themeEditor
        objectName: "themeEditor"
        title: qsTr("Custom theme")
        width: Math.min(win.width - 36, 760)
        height: Math.min(win.height - 36, 700)
        property var draft: ({})
        property var startThemes: []
        readonly property var roles: [
            {role: "background", name: qsTr("Window"), hint: qsTr("Behind everything, and the ribbon")},
            {role: "surface", name: qsTr("Panels and boxes"), hint: qsTr("Cards, lists, text boxes and buttons")},
            {role: "header", name: qsTr("Headers"), hint: qsTr("Column headings and tooltips")},
            {role: "grid", name: qsTr("Lines and borders"), hint: qsTr("Dividers and outlines")},
            {role: "text", name: qsTr("Text"), hint: qsTr("Most writing")},
            {role: "secondary", name: qsTr("Secondary text"), hint: qsTr("Notes and captions")},
            {role: "accent", name: qsTr("Accent"), hint: qsTr("Selected tabs, focus, links and the start screen")},
            {role: "copy", name: qsTr("Information"), hint: qsTr("Read-only and informational notes")},
            {role: "green", name: qsTr("Success"), hint: qsTr("Converted, checked in, on the shelf")},
            {role: "orange", name: qsTr("Warnings"), hint: qsTr("Things to look at")},
            {role: "remove", name: qsTr("Errors"), hint: qsTr("Failures and deleting")},
            {role: "edit", name: qsTr("Notes"), hint: qsTr("Edit buttons and notices")},
            {role: "pink", name: qsTr("Highlights"), hint: qsTr("Label preview lines")}
        ]
        function start() {
            startThemes = backend.themes
            const custom = backend.customTheme
            load(custom.name ? custom : Object.assign({}, win.colors.palette, {name: qsTr("My theme")}))
            open()
        }
        function load(from) {
            draft = Object.assign({}, from)
            themeName.text = draft.name || ""
            backend.previewTheme(draft)
        }
        function set(role, value) {
            const next = Object.assign({}, draft)
            next[role] = value
            draft = next
            backend.previewTheme(draft)
        }
        onClosed: backend.endThemePreview()
        contentItem: ColumnLayout {
            spacing: 10
            Caption {
                Layout.fillWidth: true
                text: qsTr("Pick each colour. The window shows the theme as you go. STACKS darkens or lightens text and accent colours a little where they'd be hard to read.")
            }
            GridLayout {
                Layout.fillWidth: true
                columns: 4
                columnSpacing: 12
                rowSpacing: 8
                Label { text: qsTr("Name") }
                TextField {
                    id: themeName
                    objectName: "themeName"
                    Layout.fillWidth: true
                    maximumLength: 60
                    onTextEdited: themeEditor.draft = Object.assign({}, themeEditor.draft, {name: text})
                }
                Label { text: qsTr("Brightness") }
                ComboBox {
                    objectName: "themeBrightness"
                    model: [qsTr("Light"), qsTr("Dark")]
                    currentIndex: themeEditor.draft.light === false ? 1 : 0
                    onActivated: themeEditor.set("light", currentIndex === 0)
                }
                Label { text: qsTr("Start from") }
                ComboBox {
                    objectName: "themeStart"
                    Layout.fillWidth: true
                    Layout.columnSpan: 3
                    model: themeEditor.startThemes
                    textRole: "name"
                    displayText: qsTr("Copy the colours of another theme…")
                    onActivated: themeEditor.load(Object.assign({}, themeEditor.startThemes[currentIndex].palette, {name: themeName.text}))
                }
            }
            Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: win.gridColor }
            ScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                contentWidth: availableWidth
                clip: true
                GridLayout {
                    width: parent.width
                    columns: width > 600 ? 2 : 1
                    columnSpacing: 20
                    rowSpacing: 6
                    Repeater {
                        model: themeEditor.roles
                        delegate: RowLayout {
                            id: roleRow
                            required property var modelData
                            readonly property string value: themeEditor.draft[modelData.role] || "#000000"
                            Layout.fillWidth: true
                            spacing: 10
                            AbstractButton {
                                id: swatch
                                objectName: "swatch-" + roleRow.modelData.role
                                implicitWidth: 40
                                implicitHeight: 32
                                Accessible.name: qsTr("Pick the %1 colour").arg(roleRow.modelData.name)
                                ToolTip.visible: hovered
                                ToolTip.text: qsTr("Pick a colour")
                                onClicked: colorPicker.pick(roleRow.modelData.role, roleRow.value)
                                background: Rectangle {
                                    radius: 4
                                    color: roleRow.value
                                    border.width: swatch.visualFocus ? 2 : 1
                                    border.color: swatch.visualFocus ? win.foregroundColor : win.colors.outline
                                }
                            }
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 0
                                Label { text: roleRow.modelData.name; font.weight: Font.DemiBold }
                                Caption { Layout.fillWidth: true; text: roleRow.modelData.hint; font.pixelSize: 12 }
                            }
                            TextField {
                                objectName: "hex-" + roleRow.modelData.role
                                Layout.preferredWidth: 96
                                text: roleRow.value
                                font.family: "monospace"
                                validator: RegularExpressionValidator { regularExpression: /#?[0-9a-fA-F]{6}/ }
                                Accessible.name: qsTr("%1 colour").arg(roleRow.modelData.name)
                                onEditingFinished: if (acceptableInput)
                                    themeEditor.set(roleRow.modelData.role, text.startsWith("#") ? text : "#" + text)
                            }
                        }
                    }
                }
            }
            Caption {
                Layout.fillWidth: true
                text: qsTr("Save writes theme.xml in the STACKS data folder, ready to copy to other computers.")
            }
            RowLayout {
                Layout.fillWidth: true
                Item { Layout.fillWidth: true }
                Button { text: qsTr("Cancel"); onClicked: themeEditor.close() }
                PrimaryButton {
                    objectName: "saveTheme"
                    text: qsTr("Save theme")
                    onClicked: if (backend.saveCustomTheme(Object.assign({}, themeEditor.draft, {name: themeName.text}))) themeEditor.close()
                }
            }
        }
    }

    ColorDialog {
        id: colorPicker
        property string role
        title: qsTr("Pick a colour")
        function pick(which, value) {
            role = which
            selectedColor = value
            open()
        }
        onAccepted: themeEditor.set(role, String(selectedColor))
    }

    FileDialog {
        id: importThemeDialog
        title: qsTr("Import a theme")
        fileMode: FileDialog.OpenFile
        nameFilters: [qsTr("STACKS themes (*.xml)")]
        onAccepted: backend.importTheme(selectedFile)
    }

    FileDialog {
        id: exportThemeDialog
        title: qsTr("Export the theme")
        fileMode: FileDialog.SaveFile
        defaultSuffix: "xml"
        nameFilters: [qsTr("STACKS themes (*.xml)")]
        onAccepted: backend.exportTheme(selectedFile)
    }

    // ---- Self Check -------------------------------------------------------------
    // The kiosk covers the whole window while it runs.
    Loader {
        id: kioskLoader
        objectName: "kioskLoader"
        anchors.fill: parent
        z: 1000
        active: backend.page === "selfcheck"
        sourceComponent: Kiosk { app: win }
    }

    // Self Check's settings, from SelfCheckSettings.qml, in a window of their own.
    SelfCheckSettings {
        id: selfCheckPages
        app: win
    }
    EditorDialog {
        id: selfCheckEditor
        objectName: "selfCheckEditor"
        title: qsTr("Self Check settings")
        width: Math.min(win.width - 36, 860)
        height: Math.min(win.height - 36, 700)
        function edit(page) {
            selfCheckTabs.currentIndex = page
            open()
        }
        contentItem: RowLayout {
            spacing: 14
            ListView {
                id: selfCheckTabs
                objectName: "selfCheckTabs"
                Layout.preferredWidth: 200
                Layout.preferredHeight: contentHeight
                Layout.alignment: Qt.AlignTop
                model: [qsTr("Kiosk"), qsTr("SIP2"), qsTr("Email"), qsTr("Receipts"), qsTr("Events and screensaver"),
                        qsTr("Reports")]
                delegate: NavigationButton {
                    required property int index
                    required property string modelData
                    width: ListView.view.width
                    text: modelData
                    checked: selfCheckTabs.currentIndex === index
                    onClicked: selfCheckTabs.currentIndex = index
                }
            }
            GridDivider {}
            // Each page is made fresh when it opens, with the saved settings.
            Loader {
                objectName: "selfCheckPage"
                Layout.fillWidth: true
                Layout.fillHeight: true
                active: selfCheckEditor.opened
                sourceComponent: [selfCheckPages.kioskPage, selfCheckPages.sipPage, selfCheckPages.emailPage,
                                  selfCheckPages.receiptsPage, selfCheckPages.eventsPage,
                                  selfCheckPages.reportsPage][selfCheckTabs.currentIndex]
            }
        }
    }
    Dialog {
        id: kioskNotReady
        objectName: "kioskNotReady"
        property string text
        anchors.centerIn: Overlay.overlay
        modal: true
        title: qsTr("Kiosk Mode isn't ready")
        width: Math.min(win.width - 36, 480)
        contentItem: Label { text: kioskNotReady.text; wrapMode: Text.Wrap }
        footer: DialogButtonBox {
            Button { text: qsTr("Close"); DialogButtonBox.buttonRole: DialogButtonBox.RejectRole }
            PrimaryButton {
                text: qsTr("Self Check settings…")
                DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
            }
        }
        onAccepted: win.openSelfCheckSettings(backend.selfCheck.staffPinSet ? 1 : 0)
    }

    // ---- Settings -----------------------------------------------------------
    EditorDialog {
        id: settingsEditor
        objectName: "settingsEditor"
        // From the ribbon, one page on its own; otherwise every page, with tabs.
        property bool single: false
        readonly property var pageTitles: [qsTr("Reader settings"), qsTr("Koha settings"), qsTr("Inventory rules"),
            qsTr("Tag formats"), qsTr("ISO output"), qsTr("Print settings"), qsTr("Item lookup"), qsTr("Title words"),
            qsTr("Sounds"), qsTr("Appearance"), qsTr("About STACKS")]
        title: single ? pageTitles[settingsTabs.currentIndex] : qsTr("Settings")
        width: Math.min(win.width - 36, single ? 660 : 820)
        // A page on its own is only as tall as it needs to be.
        readonly property Item currentPage: settingsStack.children[settingsTabs.currentIndex] ?? null
        height: Math.min(win.height - 36, single && currentPage
                         ? currentPage.implicitHeight + implicitHeaderHeight + topPadding + bottomPadding + 4 : 660)
        function editOne(page) {
            single = true
            load(page)
        }
        function edit(page) {
            single = false
            load(page)
        }
        function load(page) {
            readerEditor.load()
            kohaEditor.load()
            inventoryEditor.load()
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
                visible: !settingsEditor.single
                model: [qsTr("Reader"), qsTr("Koha"), qsTr("Inventory"), qsTr("Tag formats"), qsTr("ISO output"),
                        qsTr("Label printing"), qsTr("Label lookup"), qsTr("Title words"),
                        qsTr("Sound"), qsTr("Appearance"), qsTr("About")]
                delegate: NavigationButton {
                    required property int index
                    required property string modelData
                    width: ListView.view.width
                    text: modelData
                    checked: settingsTabs.currentIndex === index
                    onClicked: settingsTabs.currentIndex = index
                }
            }
            GridDivider { visible: !settingsEditor.single }
            StackLayout {
                id: settingsStack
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
                                : qsTr("STACKS works with FEIG HF USB readers such as the ID MR103 and ID ISC.MR102, through FEIG's feusb.dll.")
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
                                text: backend.libraryLocation || qsTr("Not found. Copy the 64-bit feusb.dll from FEIG's USB driver package next to STACKS.exe.")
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
                        OutlinedCheckBox { id: autoStart; text: qsTr("Start reading when a tool opens") }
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
                        id: kohaEditor
                        width: parent.width
                        spacing: 10
                        property string note: ""
                        property bool failed: false
                        function load() {
                            kohaUrl.text = backend.settings.kohaUrl
                            note = ""
                        }
                        function save() {
                            failed = !backend.saveSettings({kohaUrl: kohaUrl.text})
                            note = backend.status
                            if (!failed)
                                kohaUrl.text = backend.settings.kohaUrl
                            return !failed
                        }

                        // The server.
                        SettingsGroup {
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 12
                                Image {
                                    Layout.preferredWidth: 40
                                    Layout.preferredHeight: 40
                                    sourceSize: Qt.size(80, 80)
                                    source: "qrc:/icons/color/koha-settings.svg"
                                }
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2
                                    Label { text: qsTr("Koha server"); font.pixelSize: 16; font.weight: Font.DemiBold }
                                    Caption { Layout.fillWidth: true; text: qsTr("The address of Koha's staff interface, for every module.") }
                                }
                            }
                            OutlinedTextField {
                                id: kohaUrl
                                objectName: "kohaUrl"
                                Layout.fillWidth: true
                                Layout.topMargin: 4
                                placeholderText: qsTr("https://koha-staff.example.org")
                                inputMethodHints: Qt.ImhUrlCharactersOnly | Qt.ImhNoPredictiveText
                                Accessible.name: qsTr("Koha staff interface address")
                                onAccepted: kohaEditor.save()
                            }
                        }

                        // The account.
                        SettingsGroup {
                            visible: !backend.demo
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 12
                                AccountPicture { Layout.preferredWidth: 40; Layout.preferredHeight: 40 }
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2
                                    SignedInLine {
                                        visible: win.koha.signedIn
                                        size: 16
                                        nameWidth: 200
                                        nameObject: "kohaSignedIn"
                                    }
                                    Label {
                                        visible: !win.koha.signedIn
                                        text: qsTr("Not signed in")
                                        font.pixelSize: 16
                                        font.weight: Font.DemiBold
                                    }
                                    Caption {
                                        Layout.fillWidth: true
                                        text: !win.koha.signedIn ? qsTr("Use your own Koha staff username and password.")
                                            : win.koha.library || win.koha.host
                                        textFormat: Text.PlainText
                                    }
                                }
                                Button {
                                    objectName: "kohaSignIn"
                                    highlighted: !win.koha.signedIn
                                    text: win.koha.signedIn ? qsTr("Sign out") : qsTr("Save and sign in…")
                                    onClicked: {
                                        if (win.koha.signedIn)
                                            win.koha.signOut()
                                        else if (kohaEditor.save())
                                            signInDialog.start()
                                    }
                                }
                            }
                        }

                        // What to know.
                        SettingsGroup {
                            title: qsTr("Permissions and privacy")
                            GridLayout {
                                Layout.fillWidth: true
                                columns: 2
                                columnSpacing: 16
                                rowSpacing: 8
                                Repeater {
                                    model: [
                                        qsTr("Reading items"), qsTr("Your Koha account needs the catalogue permission."),
                                        qsTr("Last seen updates"), qsTr("Off until you turn them on in Inventory rules. They need edit_items, and are the only change STACKS makes in Koha."),
                                        qsTr("Your password"), qsTr("Only sent to this address, over https, and never saved."),
                                        qsTr("Ways to sign in"), qsTr("Username and password, with a two-factor code if you use one, or Koha's own login page, which also takes single sign-on.")
                                    ]
                                    delegate: Label {
                                        required property string modelData
                                        required property int index
                                        readonly property bool heading: index % 2 === 0
                                        Layout.fillWidth: !heading
                                        Layout.preferredWidth: heading ? 130 : 1
                                        Layout.alignment: Qt.AlignTop
                                        text: modelData
                                        wrapMode: Text.Wrap
                                        color: heading ? win.foregroundColor : win.secondaryColor
                                    }
                                }
                            }
                        }
                        Label {
                            objectName: "kohaNote"
                            Layout.fillWidth: true
                            visible: text.length > 0
                            text: kohaEditor.note
                            wrapMode: Text.Wrap
                            color: kohaEditor.failed ? win.dangerColor : win.successColor
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            Item { Layout.fillWidth: true }
                            Button { text: qsTr("Close"); onClicked: settingsEditor.close() }
                            PrimaryButton { objectName: "saveKoha"; text: qsTr("Save"); onClicked: kohaEditor.save() }
                        }
                    }
                }

                ScrollView {
                    contentWidth: availableWidth
                    clip: true
                    ColumnLayout {
                        id: inventoryEditor
                        width: parent.width
                        spacing: 10
                        readonly property var rules: [
                            {key: "problemWithdrawn", text: qsTr("Withdrawn")},
                            {key: "problemLost", text: qsTr("Lost (any lost status, including Missing)")},
                            {key: "problemCheckedOut", text: qsTr("Checked out")},
                            {key: "problemDamaged", text: qsTr("Damaged")},
                            {key: "problemNotForLoan", text: qsTr("Not for loan (any status, such as Reference or Ordered)")},
                            {key: "problemRestricted", text: qsTr("Restricted")},
                            {key: "problemOtherLibrary", text: qsTr("Koha shows the item at another library")},
                            {key: "problemOutOfRange", text: qsTr("Call number outside the inventory's range")},
                            {key: "problemTemporaryLocation", text: qsTr("Shelving location isn't its permanent one (such as a shelving cart)")},
                            {key: "problemSecurity", text: qsTr("Security check: the tag says on loan (its AFI), but Koha says it isn't checked out")}
                        ]
                        property var checks: ({})
                        function load() {
                            const s = backend.settings
                            const values = {}
                            for (const rule of rules)
                                values[rule.key] = s[rule.key]
                            checks = values
                            inventoryTick.checked = s.inventoryTick
                            updateLastSeen.checked = s.kohaUpdateLastSeen
                        }
                        function save() {
                            const changes = {inventoryTick: inventoryTick.checked, kohaUpdateLastSeen: updateLastSeen.checked}
                            for (const rule of rules)
                                changes[rule.key] = !!checks[rule.key]
                            backend.saveSettings(changes)
                        }
                        Caption {
                            Layout.fillWidth: true
                            text: qsTr("Items you scan are listed as problems when Koha says:")
                        }
                        Repeater {
                            model: inventoryEditor.rules
                            delegate: OutlinedCheckBox {
                                required property var modelData
                                text: modelData.text
                                checked: !!inventoryEditor.checks[modelData.key]
                                onToggled: {
                                    const values = Object.assign({}, inventoryEditor.checks)
                                    values[modelData.key] = checked
                                    inventoryEditor.checks = values
                                }
                            }
                        }
                        Caption {
                            Layout.fillWidth: true
                            text: qsTr("Items that are checked out, lost, withdrawn, on order or at another library aren't expected on the shelf, so they are never listed as missing. The security check reads each tag's AFI, which takes the reader a moment longer per tag; on-loan values are the one in Settings → ISO output, the common C2, DA, 9D and 91, and 00 on ITG 16 and Tech Logic tags.")
                        }
                        OutlinedCheckBox {
                            id: inventoryTick
                            text: qsTr("Tick for each item found (problems always buzz when sounds are on)")
                        }
                        Label {
                            Layout.topMargin: 8
                            text: qsTr("Last seen in Koha")
                            font.bold: true
                        }
                        OutlinedCheckBox {
                            id: updateLastSeen
                            objectName: "updateLastSeen"
                            text: qsTr("Update each scanned item's Last seen date in Koha")
                        }
                        Caption {
                            Layout.fillWidth: true
                            text: qsTr("The only change STACKS makes in Koha. Each item on the report you scan gets Last seen set to when you scanned it, one item at a time with a pause between, while you carry on scanning. Your Koha account needs the edit_items permission (Cataloging). Koha erases an item's extra 952 subfields when its API changes the item, so items that have any are skipped; the scanned report lists them.")
                        }
                        Caption { Layout.fillWidth: true; text: backend.status; visible: settingsEditor.opened && text.length > 0 }
                        RowLayout {
                            Layout.fillWidth: true
                            Item { Layout.fillWidth: true }
                            Button { text: qsTr("Close"); onClicked: settingsEditor.close() }
                            PrimaryButton { objectName: "saveInventory"; text: qsTr("Save"); onClicked: inventoryEditor.save() }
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
                            danish.checked = s.danish
                            threeM.checked = s.threeM
                            plainText.checked = s.plainText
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
                            backend.saveSettings({danish: danish.checked, threeM: threeM.checked, plainText: plainText.checked,
                                                  itg16: itg16.checked, itgHeaders: itgHeaders.text, techLogic: techLogic.checked,
                                                  techLogicLayout: tlLayout.currentValue, finalCharacter: finalCharacter.currentValue,
                                                  barcodeLength: barcodeLength.value, barcodePrefix: barcodePrefix.text,
                                                  checkDigit: checkDigit.checked})
                        }
                        Caption {
                            Layout.fillWidth: true
                            text: qsTr("Barcode rules decide which decoded item IDs Retagger writes and which barcodes Tag Writer takes, and pick the Tech Logic layout when the bytes can be read more than one way. Inventory reads the same formats.")
                        }
                        SettingsGroup {
                            title: qsTr("Danish data model and ISO 28560-3")
                            OutlinedCheckBox { id: danish; text: qsTr("Read Danish data model tags") }
                            Caption { Layout.fillWidth: true; text: qsTr("Used in the Nordic countries, Germany and elsewhere: a fixed layout with the item ID in bytes 3 to 18 and the owner library, checked by a CRC. Retagger rewrites them as ISO 28560-2, so turn this off to leave them as they are. Patron cards are never changed.") }
                        }
                        SettingsGroup {
                            title: qsTr("3M")
                            OutlinedCheckBox { id: threeM; text: qsTr("Read 3M alphanumeric tags") }
                            Caption { Layout.fillWidth: true; text: qsTr("Byte 0 is 04 and the item ID is text in bytes 4 to 19. With \"Keep the tag's current state\" (ISO output), 3M's AFI D7 (secured) and DA (checked out) carry over.") }
                        }
                        SettingsGroup {
                            title: qsTr("Plain text")
                            OutlinedCheckBox { id: plainText; text: qsTr("Read item IDs stored as plain text") }
                            Caption { Layout.fillWidth: true; text: qsTr("Some systems write the barcode as text from byte 0. Only IDs that match the barcode rules are recognized.") }
                        }
                        SettingsGroup {
                            title: qsTr("ITG 16")
                            OutlinedCheckBox { id: itg16; text: qsTr("Read ITG 16 tags") }
                            RowLayout {
                                Label { text: qsTr("Header byte values") }
                                OutlinedTextField { id: itgHeaders; Layout.preferredWidth: 140; Accessible.name: qsTr("ITG 16 header byte values") }
                            }
                            Caption { Layout.fillWidth: true; text: qsTr("Hexadecimal values allowed in byte 0, separated by commas. The item ID is ASCII in bytes 4 to 19. Its AFI is 01 for security on and 00 for off: Staff Circ keeps that pair on ITG 16 tags it doesn't rewrite, and with \"Keep the tag's current state\" (ISO output) it carries over.") }
                        }
                        SettingsGroup {
                            title: qsTr("Tech Logic Item")
                            OutlinedCheckBox { id: techLogic; text: qsTr("Read Tech Logic tags") }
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
                            Caption { Layout.fillWidth: true; text: qsTr("Tech Logic stores the barcode as a number in bytes 12 to 19, so leading zeros are restored to the barcode length below. Its AFI is 01 for security on and 00 for off: Staff Circ keeps that pair on Tech Logic tags it doesn't rewrite, and with \"Keep the tag's current state\" (ISO output) it carries over.") }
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
                            text: qsTr("Retagger and Tag Writer write ISO 28560-2 data with DSFID 06: the item ID as the primary item identifier, followed by the owner institution when you enter one. They never lock tag memory. Tag Writer gives new tags the AFI for items in the library, or the one for items on loan when that's chosen below. Staff Circ sets these two AFIs when Koha checks items in and out.")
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
                            text: qsTr("07 and C2 are the ISO 28560 values. Match what your security gates and returns machine expect. \"Keep\" reads the old AFI as its format means it: C2, 3M's DA, the legacy 9D and 91, and 00 on ITG 16 and Tech Logic tags are on loan, and anything else is in the library.")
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

                // Spine Labels' own settings, from SpineLabels.qml.
                Loader {
                    objectName: "labelPrintSettings"
                    active: settingsEditor.opened && settingsTabs.currentIndex === win.settingsPages.labelPrint
                    sourceComponent: labelsPage.printSettings
                }
                Loader {
                    objectName: "labelLookupSettings"
                    active: settingsEditor.opened && settingsTabs.currentIndex === win.settingsPages.labelLookup
                    sourceComponent: labelsPage.lookupSettings
                }
                Loader {
                    objectName: "titleWordSettings"
                    active: settingsEditor.opened && settingsTabs.currentIndex === win.settingsPages.titleWords
                    sourceComponent: labelsPage.titleWordSettings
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
                            text: qsTr("Play a short tone for tags that are already done")
                        }
                        Caption {
                            Layout.fillWidth: true
                            Layout.topMargin: -6
                            leftPadding: 30
                            text: qsTr("Already ISO or only read (Retagger), or already holding the barcode (Tag Writer).")
                        }
                        GridLayout {
                            Layout.fillWidth: true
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
                        Flow {
                            Layout.fillWidth: true
                            spacing: 6
                            Button { text: qsTr("Play converted"); onClicked: backend.playSound("success") }
                            Button { text: qsTr("Play already ISO"); onClicked: backend.playSound("notice") }
                            Button { text: qsTr("Play found"); onClicked: backend.playSound("tick") }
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

                ScrollView {
                    objectName: "appearancePage"
                    contentWidth: availableWidth
                    clip: true
                    ColumnLayout {
                        width: parent.width
                        spacing: 10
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
                        // A theme of your own, saved as theme.xml to copy to other computers.
                        Label { Layout.topMargin: 8; text: qsTr("Custom theme"); font.bold: true }
                        Caption {
                            Layout.fillWidth: true
                            text: backend.customTheme.name
                                ? qsTr("%1 is saved as theme.xml in the STACKS data folder. To use it on another computer, export it and import it there, or copy theme.xml into that computer's data folder.").arg(backend.customTheme.name)
                                : qsTr("Pick your own colours, starting from any theme. STACKS saves it as theme.xml in its data folder, so you can copy it to other computers.")
                        }
                        Flow {
                            Layout.fillWidth: true
                            spacing: 8
                            PrimaryButton {
                                objectName: "createTheme"
                                text: backend.customTheme.name ? qsTr("Edit custom theme…") : qsTr("Create custom theme…")
                                onClicked: themeEditor.start()
                            }
                            Button {
                                objectName: "importTheme"
                                text: qsTr("Import theme…")
                                onClicked: importThemeDialog.open()
                            }
                            Button {
                                objectName: "exportTheme"
                                enabled: !!backend.customTheme.name
                                text: qsTr("Export theme…")
                                onClicked: exportThemeDialog.open()
                            }
                            Button {
                                enabled: !!backend.customTheme.name
                                text: qsTr("Delete custom theme")
                                onClicked: backend.deleteCustomTheme()
                            }
                            Button {
                                text: qsTr("Open data folder")
                                onClicked: backend.openDataFolder()
                            }
                        }
                        Caption {
                            Layout.fillWidth: true
                            visible: settingsEditor.opened && backend.status.length > 0
                            text: backend.status
                        }
                        Button {
                            Layout.alignment: Qt.AlignRight
                            text: qsTr("Close")
                            onClicked: settingsEditor.close()
                        }
                    }
                }

                // About, laid out as Windows' About boxes are: one column, all
                // of it aligned left, with Close at the bottom right.
                ColumnLayout {
                    id: aboutPage
                    readonly property var licenseLines: backend.licenseText.trim().split("\n")
                    Layout.fillWidth: true
                    spacing: 10
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 14
                        Image {
                            objectName: "aboutLogo"
                            Layout.alignment: Qt.AlignTop
                            Layout.preferredWidth: 56
                            Layout.preferredHeight: 56
                            sourceSize: Qt.size(112, 112)
                            fillMode: Image.PreserveAspectFit
                            source: "qrc:/stacks.svg"
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            Label {
                                objectName: "aboutAppName"
                                text: qsTr("STACKS")
                                font.pixelSize: 24
                                font.bold: true
                            }
                            Label {
                                Layout.fillWidth: true
                                text: qsTr("Staff Toolkit for Automated Circulation, Koha and Self Check Out")
                                wrapMode: Text.Wrap
                            }
                            Label {
                                objectName: "aboutVersion"
                                text: qsTr("Version %1").arg(updates.version)
                                color: win.secondaryColor
                            }
                        }
                    }
                    Caption {
                        Layout.fillWidth: true
                        text: qsTr("Library RFID tools for FEIG readers and wands, spine labels from Koha, and a self-checkout kiosk. Staff Circ lets Koha check items in and out with the reader; Tag Writer writes barcodes to new tags; Retagger rewrites older library tags as ISO 28560-2; Inventory and Shelf Order check shelves against a report from Koha; Inspector shows everything on a tag; Spine Labels prints spine labels from your branches' templates; and Self Check lets patrons check items out themselves, through Koha's SIP2 server.")
                    }
                    Rectangle {
                        objectName: "aboutDisclaimer"
                        Layout.fillWidth: true
                        implicitHeight: disclaimerText.implicitHeight + 20
                        radius: 4
                        color: Qt.alpha(win.warningColor, win.colors.light ? 0.10 : 0.12)
                        border.color: Qt.alpha(win.warningColor, 0.55)
                        Label {
                            id: disclaimerText
                            objectName: "aboutDisclaimerText"
                            anchors.fill: parent
                            anchors.margins: 10
                            wrapMode: Text.Wrap
                            text: qsTr("Unofficial and experimental. STACKS is an independent project: it isn't part of the Koha project, and isn't affiliated with, endorsed by or supported by the Koha community, ByWater Solutions, FEIG or MK Solutions, whose names appear only to say what STACKS works with. It comes with no warranty: try it with test items and a test Koha before relying on it.")
                        }
                    }
                    Label {
                        Layout.topMargin: 4
                        text: qsTr("License")
                        font.bold: true
                    }
                    Label {
                        Layout.fillWidth: true
                        Layout.topMargin: -6
                        text: qsTr("STACKS is licensed under the GNU General Public License version 3 (GPLv3).")
                        wrapMode: Text.Wrap
                    }
                    // The license as a document: its own title and date are
                    // centred at the top, as the GPL sets them out.
                    Rectangle {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Layout.preferredHeight: 220
                        radius: 4
                        color: win.colors.surface
                        border.color: win.colors.outline
                        ScrollView {
                            objectName: "gplLicenseScroll"
                            anchors.fill: parent
                            anchors.margins: 1
                            contentWidth: availableWidth
                            clip: true
                            ColumnLayout {
                                width: parent.width
                                spacing: 2
                                Label {
                                    objectName: "gplLicenseHeading"
                                    Layout.fillWidth: true
                                    Layout.topMargin: 10
                                    text: (aboutPage.licenseLines[0] || "").trim()
                                    horizontalAlignment: Text.AlignHCenter
                                    wrapMode: Text.Wrap
                                    font.bold: true
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: (aboutPage.licenseLines[1] || "").trim()
                                    horizontalAlignment: Text.AlignHCenter
                                    wrapMode: Text.Wrap
                                }
                                TextArea {
                                    objectName: "gplLicenseText"
                                    Layout.fillWidth: true
                                    text: aboutPage.licenseLines.slice(2).join("\n").trim()
                                    topPadding: 10
                                    bottomPadding: 10
                                    leftPadding: 12
                                    rightPadding: 12
                                    readOnly: true
                                    selectByMouse: true
                                    wrapMode: TextEdit.Wrap
                                    background: null
                                    Accessible.name: qsTr("GPLv3 license text")
                                }
                            }
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        Button {
                            objectName: "checkForUpdates"
                            text: qsTr("Check for updates")
                            enabled: !updates.checking
                            onClicked: updates.check()
                        }
                        Caption {
                            objectName: "updateStatus"
                            Layout.fillWidth: true
                            text: updates.status
                            elide: Text.ElideRight
                        }
                        Button {
                            visible: updates.latestVersion.length > 0
                            text: qsTr("View release")
                            onClicked: Qt.openUrlExternally(updates.releaseUrl)
                        }
                    }
                    RowLayout {
                        objectName: "aboutMoreInfo"
                        Layout.fillWidth: true
                        Layout.topMargin: 4
                        spacing: 6
                        Label { text: qsTr("Project page:") }
                        Button {
                            id: projectLink
                            objectName: "projectLink"
                            readonly property url repository: "https://www.github.com/Ampleforth/Koha-STACKS"
                            text: "www.github.com/Ampleforth/Koha-STACKS"
                            Accessible.name: qsTr("Open STACKS on GitHub")
                            flat: true
                            leftPadding: 2
                            rightPadding: 2
                            onClicked: Qt.openUrlExternally(repository)
                            contentItem: Label {
                                text: projectLink.text
                                color: win.selectionColor
                                font.underline: true
                                verticalAlignment: Text.AlignVCenter
                            }
                        }
                        Item { Layout.fillWidth: true }
                        Button {
                            text: qsTr("Close")
                            onClicked: settingsEditor.close()
                        }
                    }
                }
            }
        }
    }

    // Signing in to Koha with a staff account, and out again.
    Dialog {
        id: signInDialog
        objectName: "signInDialog"
        title: form ? qsTr("Sign in to Koha") : qsTr("Koha account")
        width: browser ? Math.min(920, win.width - 40) : 440
        height: browser ? Math.min(760, win.height - 40) : implicitHeight
        anchors.centerIn: Overlay.overlay
        modal: true
        closePolicy: Popup.CloseOnEscape
        // What the sign-in was for, and what to do if it's given up.
        property var run: null
        property var cancelled: null
        readonly property bool working: win.koha.state === "working"
        readonly property bool code: win.koha.state === "code"
        // The server's address can be changed here too; it's asked for while
        // there's none. The session goes on until another one starts.
        property bool editServer: false
        // Koha's own login page, where the form can't sign in; remembered for
        // that address.
        property bool browser: false
        property string serverProblem: ""
        readonly property bool form: !win.koha.signedIn || editServer

        function useBrowser() {
            serverProblem = ""
            if (!saveServer())
                return
            if (win.koha.signedIn)
                win.koha.signOut()
            browser = true
        }
        function changeServer() {
            browser = false
            signInServer.text = backend.settings.kohaUrl
            serverProblem = ""
            editServer = true
            signInServer.forceActiveFocus()
            signInServer.selectAll()
        }
        // Saves the address typed; false, saying why, when it can't be used.
        function saveServer() {
            serverProblem = ""
            if (!editServer)
                return true
            if (signInServer.text.trim().length === 0)
                serverProblem = qsTr("Enter the address of Koha's staff interface.")
            else if (!backend.saveSettings({kohaUrl: signInServer.text}))
                serverProblem = backend.status
            if (serverProblem.length > 0) {
                signInServer.forceActiveFocus()
                return false
            }
            editServer = false
            return true
        }

        function start(then, otherwise) {
            serverProblem = ""
            signInServer.text = backend.settings.kohaUrl
            editServer = win.koha.state === "none"
            browser = !win.koha.signedIn && !editServer && backend.settings.kohaBrowserUrl === backend.settings.kohaUrl
            run = then || null
            cancelled = otherwise || null
            signInUser.text = win.koha.signedIn ? "" : win.koha.user
            signInPassword.text = ""
            signInCode.text = ""
            open()
        }
        function submit() {
            if (working)
                return
            if (code) {
                win.koha.submitCode(signInCode.text)
                signInCode.text = ""
            } else {
                if (!saveServer())
                    return
                if (win.koha.signedIn)
                    win.koha.signOut()
                win.koha.signIn(signInUser.text, signInPassword.text)
                signInPassword.text = ""
            }
        }
        function focusField() {
            if (code)
                signInCode.forceActiveFocus()
            else if (editServer)
                signInServer.forceActiveFocus()
            else if (signInUser.text.length > 0)
                signInPassword.forceActiveFocus()
            else
                signInUser.forceActiveFocus()
        }
        onOpened: if (!browser) focusField()
        onClosed: {
            signInPassword.text = ""
            signInCode.text = ""
            browser = false
            win.koha.cancelSignIn()
            const otherwise = cancelled
            run = null
            cancelled = null
            if (otherwise)
                otherwise()
        }
        Connections {
            target: win.koha
            enabled: signInDialog.opened
            function onSignedInChanged() {
                if (!win.koha.signedIn)
                    return
                backend.rememberKohaBrowser(signInDialog.browser)
                const then = signInDialog.run
                signInDialog.cancelled = null
                signInDialog.close()
                if (then)
                    Qt.callLater(then)
            }
            // The boxes were off while Koha answered.
            function onChanged() {
                if (signInDialog.browser)
                    return
                if (win.koha.state === "out" && win.koha.needsBrowser)
                    signInDialog.browser = true
                else if (!signInDialog.working && !win.koha.signedIn)
                    Qt.callLater(signInDialog.focusField)
            }
        }
        contentItem: ColumnLayout {
            spacing: 12
            Caption {
                visible: signInDialog.browser
                Layout.fillWidth: true
                text: qsTr("Sign in on your library's own Koha page. If it asks you to show you're human, do that first. STACKS doesn't read your password, and closes this page once you're signed in.")
            }
            Loader {
                objectName: "kohaBrowser"
                active: signInDialog.browser
                visible: active
                source: "qrc:/KohaBrowser.qml"
                Layout.fillWidth: true
                Layout.fillHeight: true
            }
            AccountPicture { visible: !signInDialog.browser; Layout.alignment: Qt.AlignHCenter; Layout.topMargin: 4 }
            SignedInLine {
                visible: !signInDialog.form
                Layout.alignment: Qt.AlignHCenter
                nameObject: "signedInName"
            }
            Label {
                visible: !signInDialog.form && win.koha.library.length > 0
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                text: win.koha.library
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
            }
            Label {
                visible: signInDialog.code
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                text: qsTr("Enter the two-factor code for %1.").arg(win.koha.user)
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
            }
            // Which Koha, and a way to choose another.
            Rectangle {
                visible: !signInDialog.editServer && !signInDialog.browser
                Layout.fillWidth: true
                implicitHeight: 42
                radius: 6
                color: Qt.alpha(win.foregroundColor, 0.04)
                border.color: win.gridColor
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    anchors.rightMargin: 4
                    spacing: 8
                    Image {
                        Layout.preferredWidth: 20
                        Layout.preferredHeight: 20
                        sourceSize: Qt.size(40, 40)
                        source: "qrc:/icons/color/koha-settings.svg"
                    }
                    Label {
                        objectName: "signInHost"
                        Layout.fillWidth: true
                        text: win.koha.host
                        textFormat: Text.PlainText
                        elide: Text.ElideMiddle
                    }
                    Button {
                        objectName: "changeServer"
                        visible: !signInDialog.code
                        enabled: !signInDialog.working
                        flat: true
                        text: qsTr("Change…")
                        Accessible.name: qsTr("Change the Koha server")
                        onClicked: signInDialog.changeServer()
                    }
                }
            }
            GridLayout {
                visible: signInDialog.form && !signInDialog.browser
                enabled: !signInDialog.working
                columns: 1
                columnSpacing: 12
                rowSpacing: 6
                Layout.fillWidth: true
                Label { text: qsTr("Koha staff address"); visible: signInDialog.editServer }
                OutlinedTextField {
                    id: signInServer
                    objectName: "signInServer"
                    visible: signInDialog.editServer
                    Layout.fillWidth: true
                    placeholderText: qsTr("https://koha-staff.example.org")
                    inputMethodHints: Qt.ImhUrlCharactersOnly | Qt.ImhNoPredictiveText
                    Accessible.name: qsTr("Koha staff interface address")
                    onAccepted: signInUser.forceActiveFocus()
                }
                Label { text: qsTr("Username"); visible: !signInDialog.code }
                OutlinedTextField {
                    id: signInUser
                    objectName: "signInUser"
                    visible: !signInDialog.code
                    Layout.fillWidth: true
                    Accessible.name: qsTr("Koha username")
                    onAccepted: signInPassword.forceActiveFocus()
                }
                Label { text: qsTr("Password"); visible: !signInDialog.code }
                OutlinedTextField {
                    id: signInPassword
                    objectName: "signInPassword"
                    visible: !signInDialog.code
                    Layout.fillWidth: true
                    echoMode: TextInput.Password
                    inputMethodHints: Qt.ImhHiddenText | Qt.ImhSensitiveData | Qt.ImhNoPredictiveText
                    Accessible.name: qsTr("Koha password")
                    onAccepted: signInDialog.submit()
                }
                Label { text: qsTr("Code"); visible: signInDialog.code }
                OutlinedTextField {
                    id: signInCode
                    objectName: "signInCode"
                    visible: signInDialog.code
                    Layout.fillWidth: true
                    Accessible.name: qsTr("Two-factor code")
                    onAccepted: signInDialog.submit()
                }
            }
            Caption {
                visible: signInDialog.form && !signInDialog.code && !signInDialog.browser
                Layout.fillWidth: true
                text: qsTr("Use your own Koha staff account. STACKS never saves your password: you stay signed in until you sign out, close STACKS, or Koha ends the session.")
            }
            Label {
                objectName: "signInMessage"
                Layout.fillWidth: true
                visible: text.length > 0 && !(signInDialog.browser && win.koha.needsBrowser)
                text: signInDialog.working ? qsTr("Signing in…") : (signInDialog.serverProblem || win.koha.message)
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                color: signInDialog.working || signInDialog.code ? win.secondaryColor : win.dangerColor
            }
            RowLayout {
                Layout.fillWidth: true
                Layout.topMargin: 6
                Button {
                    visible: signInDialog.code
                    text: qsTr("Email me a code")
                    onClicked: win.koha.emailCode()
                }
                Button {
                    objectName: "useBrowser"
                    visible: signInDialog.form && !signInDialog.code && !signInDialog.browser
                    enabled: !signInDialog.working
                    flat: true
                    text: qsTr("Use Koha's own page…")
                    onClicked: signInDialog.useBrowser()
                }
                Button {
                    objectName: "browserChangeServer"
                    visible: signInDialog.browser
                    flat: true
                    text: qsTr("Change server…")
                    onClicked: signInDialog.changeServer()
                }
                Item { Layout.fillWidth: true }
                Button { text: signInDialog.form ? qsTr("Cancel") : qsTr("Close"); onClicked: signInDialog.close() }
                Button {
                    objectName: "signOut"
                    visible: !signInDialog.form
                    text: qsTr("Sign out")
                    onClicked: {
                        win.koha.signOut()
                        signInDialog.close()
                    }
                }
                PrimaryButton {
                    objectName: "signInButton"
                    visible: signInDialog.form && !signInDialog.browser
                    enabled: !signInDialog.working
                    text: signInDialog.code ? qsTr("Verify code") : qsTr("Sign in")
                    onClicked: signInDialog.submit()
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
        standardButtons: Dialog.Yes | Dialog.Cancel
        contentItem: Caption {
            text: backend.page === "writer"
                ? qsTr("The list and counts are cleared. %1 keeps every result.").arg("tag-writer-log.csv")
                : qsTr("The list and counts are cleared, and tags read again after this are listed again. %1 keeps every result.").arg("retag-log.csv")
        }
        onAccepted: backend.page === "writer" ? win.writer.clearResults() : backend.clearResults()
    }

    // Staff Circ's Manual security toggle: Koha can't see the reader while
    // this is open.
    Dialog {
        id: manualDialog
        objectName: "manualDialog"
        title: qsTr("Manual security toggle")
        width: Math.min(600, win.width - 80)
        height: Math.min(560, win.height - 80)
        anchors.centerIn: Overlay.overlay
        modal: true
        standardButtons: Dialog.Close
        onOpened: win.circ.manual = true
        onClosed: win.circ.manual = false
        Connections {
            target: win.circ
            function onManualChanged() {
                if (!win.circ.manual && manualDialog.opened)
                    manualDialog.close()
            }
        }
        contentItem: ColumnLayout {
            spacing: 12
            Caption {
                Layout.fillWidth: true
                text: qsTr("Put items on the reader and turn their security on or off. Nothing is checked in or out: Koha can't see the reader while this window is open, and items put on it now stay hidden from Koha until you lift them off.")
            }
            ListView {
                id: manualList
                objectName: "manualList"
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumHeight: 120
                clip: true
                spacing: 6
                model: win.circ.items
                ScrollBar.vertical: ScrollBar {}
                delegate: Rectangle {
                    id: manualRow
                    required property var modelData
                    readonly property bool hasItem: (modelData.itemId || "").length > 0
                    readonly property bool failed: modelData.actionOutcome === "failed"
                    width: ListView.view.width - 12
                    implicitHeight: manualRowContent.implicitHeight + 16
                    radius: 4
                    color: win.tableHeaderColor
                    RowLayout {
                        id: manualRowContent
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.leftMargin: 12
                        anchors.rightMargin: 12
                        spacing: 8
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            Label {
                                Layout.fillWidth: true
                                text: manualRow.hasItem ? manualRow.modelData.itemId : qsTr("No item ID")
                                font.bold: true
                                font.family: manualRow.hasItem ? "monospace" : Qt.application.font.family
                                color: manualRow.hasItem ? win.foregroundColor : win.secondaryColor
                                elide: Text.ElideRight
                            }
                            Caption {
                                Layout.fillWidth: true
                                text: manualRow.failed ? (manualRow.modelData.actionMessage || "")
                                    : [manualRow.modelData.formatName || "",
                                       manualRow.modelData.afi ? qsTr("AFI %1").arg(manualRow.modelData.afi) : ""]
                                      .filter(part => part.length > 0).join(" · ")
                                color: manualRow.failed ? win.dangerColor : win.secondaryColor
                            }
                        }
                        Chip {
                            visible: manualRow.hasItem
                            text: manualRow.modelData.mixed ? qsTr("Security partly on")
                                : manualRow.modelData.secured ? qsTr("Security on") : qsTr("Security off")
                            tint: manualRow.modelData.mixed ? win.warningColor
                                : manualRow.modelData.secured ? win.successColor : win.selectionColor
                        }
                        Button {
                            objectName: "manualToggleSecurity"
                            visible: manualRow.hasItem
                            enabled: backend.running && backend.readerState === "ready"
                            text: manualRow.modelData.secured ? qsTr("Turn off") : qsTr("Turn on")
                            Accessible.name: manualRow.modelData.secured ? qsTr("Turn security off for %1").arg(manualRow.modelData.itemId)
                                                                         : qsTr("Turn security on for %1").arg(manualRow.modelData.itemId)
                            onClicked: win.circ.setSecurity(manualRow.modelData.itemId, !manualRow.modelData.secured)
                        }
                    }
                }
                Caption {
                    anchors.centerIn: parent
                    width: parent.width - 40
                    horizontalAlignment: Text.AlignHCenter
                    visible: manualList.count === 0
                    text: backend.running ? qsTr("Put an item on the reader.") : qsTr("Reading is paused: resume reading in Staff Circ.")
                }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Button {
                    objectName: "manualAllOn"
                    text: qsTr("All on")
                    enabled: manualList.count > 0 && backend.running
                    onClicked: win.circ.setAllSecurity(true)
                }
                Button {
                    objectName: "manualAllOff"
                    text: qsTr("All off")
                    enabled: manualList.count > 0 && backend.running
                    onClicked: win.circ.setAllSecurity(false)
                }
                Caption {
                    Layout.fillWidth: true
                    text: win.circ.status
                    elide: Text.ElideRight
                    wrapMode: Text.NoWrap
                }
            }
        }
    }

    Dialog {
        id: endDialog
        objectName: "endDialog"
        title: qsTr("End this inventory?")
        width: 520
        anchors.centerIn: Overlay.overlay
        modal: true
        readonly property int waiting: win.inv.lastSeen.waiting || 0
        contentItem: ColumnLayout {
            spacing: 12
            Caption {
                Layout.fillWidth: true
                text: qsTr("Save the reports first: the missing items, the problem items, and every scan with its result, as three CSV files. Ending clears the lists and stops the reader; STACKS keeps this inventory's report and scans in the data folder as the previous inventory.")
            }
            Label {
                objectName: "endWaiting"
                Layout.fillWidth: true
                visible: endDialog.waiting > 0
                text: endDialog.waiting === 1 ? qsTr("1 item is still waiting for its Last seen update in Koha. Ending now drops it.")
                                              : qsTr("%1 items are still waiting for their Last seen update in Koha. Ending now drops them.").arg(win.number(endDialog.waiting))
                color: win.warningColor
                wrapMode: Text.Wrap
            }
            RowLayout {
                Layout.fillWidth: true
                Layout.topMargin: 6
                Item { Layout.fillWidth: true }
                Button { text: qsTr("Cancel"); onClicked: endDialog.close() }
                Button {
                    objectName: "endWithoutSaving"
                    text: qsTr("End without saving")
                    onClicked: {
                        endDialog.close()
                        win.inv.discard()
                    }
                }
                PrimaryButton {
                    objectName: "saveAndEnd"
                    text: qsTr("Save reports and end…")
                    onClicked: {
                        endDialog.close()
                        exportAllDialog.start(true)
                    }
                }
            }
        }
    }

    Dialog {
        id: sweepDialog
        objectName: "sweepDialog"
        title: qsTr("Start a new sweep?")
        width: 460
        anchors.centerIn: Overlay.overlay
        modal: true
        standardButtons: Dialog.Yes | Dialog.Cancel
        contentItem: Caption {
            text: qsTr("The scans so far are cleared and every tag counts again; the report stays. Start a new sweep for each run of shelves you scan in one go. Export the lists first if you need them.")
        }
        onAccepted: win.shelf.newSweep()
    }

    Dialog {
        id: quitDialog
        width: 430
        title: qsTr("A tag is being written")
        anchors.centerIn: Overlay.overlay
        modal: true
        standardButtons: Dialog.Yes | Dialog.Cancel
        contentItem: Caption { text: qsTr("Quitting now can leave the tag half written. STACKS only finishes it if the tag is placed on the reader again before it closes. Quit anyway?") }
        onAccepted: Qt.quit()
    }

    Dialog {
        id: labelsQuitDialog
        width: 430
        title: qsTr("Quit with labels unprinted?")
        anchors.centerIn: Overlay.overlay
        modal: true
        standardButtons: Dialog.Yes | Dialog.Cancel
        contentItem: Caption { text: qsTr("Spine Labels' barcode queue and any label or template edits that aren't saved will be lost.") }
        onAccepted: {
            win.quitting = true
            win.close()
        }
    }

    // Help: a table of contents, and one page per topic with a back arrow to
    // it. Each module's page says what it does, lists its settings, and says
    // how to set it up, linking to the general setup pages where it needs one.
    Dialog {
        id: helpDialog
        objectName: "help"
        title: qsTr("STACKS Help")
        width: Math.min(760, win.width - 40)
        height: Math.min(700, win.height - 40)
        focus: true
        anchors.centerIn: Overlay.overlay
        modal: true
        standardButtons: Dialog.Close

        // The topic showing, by id; empty for the table of contents.
        property string topic: ""
        readonly property var current: sections.find(entry => entry.id === topic) || null
        onAboutToShow: show("")

        function show(id) {
            topic = sections.some(entry => entry.id === id) ? id : ""
            helpScroll.ScrollBar.vertical.position = 0
        }
        // Links in the text name a topic as "#id".
        function follow(link) {
            if (link.startsWith("https://"))
                Qt.openUrlExternally(link)
            else
                show(link.replace(/^#/, ""))
        }

        readonly property var groups: [
            {title: qsTr("Getting started"), ids: ["start"]},
            {title: qsTr("Setup"), ids: ["feusb", "wand", "koha"]},
            {title: qsTr("Modules"), ids: ["staffcirc", "writer", "retagger", "labels", "inspector", "inventory", "shelforder", "selfcheck"]},
            {title: qsTr("More"), ids: ["shortcuts", "themes"]}
        ]

        readonly property var sections: [
            {id: "start", title: qsTr("Getting around"), icon: "qrc:/stacks.svg",
             summary: qsTr("The menus, the ribbon, and where the settings are."),
             about: [qsTr("The start screen sorts the modules into five menus: Circulation (Staff Circ, Tag Writer, Retagger), Cataloging (Spine Labels, Tag Writer, Inspector), Wand (Retagger, Inventory, Shelf Order), Other (Inspector, Retagger, Tag Writer) and <a href=\"#selfcheck\">Self Check</a> (its settings, Kiosk Mode and Kiosk Stats). Click a module to open it, or press Alt+1 to Alt+7."),
                     qsTr("Inside a module, the menus become tabs along the top with the ribbon underneath, as in Word or Excel. The ribbon has the other modules on the same menu, the module's own commands, the Reader group (Connect or Disconnect, Ctrl+R, and Test) and a button for each setting the module uses, which opens it in its own window. All settings (Ctrl+,) opens them together. Menu (Alt+Left) goes back to the start screen, and every window closes with the X at its top right."),
                     qsTr("Every module except Spine Labels uses the same FEIG reader or wand. The reader connects when a module opens, and is free for other programs while the start screen is showing. Before the first use, see the Setup pages: <a href=\"#feusb\">USB readers and feusb.dll</a>, <a href=\"#wand\">PRH200 wands</a> and <a href=\"#koha\">Setting up Koha</a>.")],
             settings: [{name: qsTr("Reader settings"), text: qsTr("which reader STACKS uses and how it talks to it. See <a href=\"#feusb\">USB readers and feusb.dll</a>.")},
                        {name: qsTr("Sounds"), text: qsTr("sounds on or off, the short tone for tags that are already done, and your own sounds for converted and problem tags.")},
                        {name: qsTr("Appearance"), text: qsTr("the theme. See <a href=\"#themes\">Themes</a>.")}],
             setup: [], more: []},

            {id: "feusb", title: qsTr("USB readers and feusb.dll"), icon: "qrc:/icons/color/reader-settings.svg",
             summary: qsTr("FEIG's USB driver and feusb.dll, for readers such as the ID MR103."),
             about: [qsTr("USB readers such as the ID MR103 and ID ISC.MR102 talk to STACKS through FEIG's USB driver and its feusb.dll. The DLL is FEIG's file: it doesn't come with STACKS, so each computer needs a copy next to STACKS.exe.")],
             settings: [{name: qsTr("Reader"), text: qsTr("FEIG USB reader, FEIG network reader (a PRH200 wand, over Wi-Fi or LAN) or the simulated reader, which needs no hardware.")},
                        {name: qsTr("Bus address"), text: qsTr("FF reaches a single reader at any address.")},
                        {name: qsTr("Poll interval"), text: qsTr("how often STACKS checks for new tags, in milliseconds.")},
                        {name: qsTr("Block byte order"), text: qsTr("reversed, the FEIG default, unless your reader is set up otherwise.")},
                        {name: qsTr("Start reading when a tool opens"), text: qsTr("connects as soon as a module that uses the reader opens.")},
                        {name: qsTr("Log reader communication"), text: qsTr("saves every frame sent to and received from the reader in reader-communication.log, for working out a problem.")}],
             setup: [qsTr("Download FEIG ID USB Driver for Windows 10/11 (version 3.26 or later) from the HF Readers / UHF Readers section of <a href=\"https://www.feig.de/en/drivers/\">FEIG's drivers page</a>, or directly as <a href=\"https://www.feig.de/wp-content/uploads/setup_feigidusb_v3.26.0_win10_build2020120901.zip\">setup_feigidusb_v3.26.0_win10_build2020120901.zip</a>. Unzip it and run the setup_feigidusb installer in it."),
                     qsTr("From the same unzipped folder, copy the 64-bit DLL, feusb.dll\\feusb.dll x64\\feusb.dll (version 6 or later), into the STACKS folder, next to STACKS.exe."),
                     qsTr("Plug in the reader, and close other programs that use it, such as the returns machine software, QuickConnect or ISOStart: only one program can open a reader at a time."),
                     qsTr("In Reader settings, choose FEIG USB reader and save. Then open a module and press Test on the ribbon: it shows the reader's firmware when it works, and saves every attempt in connection-test.txt next to STACKS.exe.")],
             more: []},

            {id: "wand", title: qsTr("PRH200 wands"), icon: "qrc:/icons/color/connect.svg",
             summary: qsTr("FEIG's ID ISC.PRH200 wand, over Wi-Fi or LAN."),
             about: [qsTr("FEIG's ID ISC.PRH200 wand connects over Wi-Fi or a network cable. It needs no driver or DLL, but it has to be in ISO Host Mode so STACKS can give it commands.")],
             settings: [{name: qsTr("Reader"), text: qsTr("FEIG network reader, in Reader settings.")},
                        {name: qsTr("IP address and Port"), text: qsTr("the wand's address, and its port: usually 10001.")}],
             setup: [qsTr("Put the wand in ISO Host Mode with FEIG's ISOStart. In Scan, Buffered Read or Notification mode it collects tags on its own and refuses STACKS's commands; the Reader panel says so."),
                     qsTr("Find its IP address, for example with FEIG's Reader Discovery Tool, and make sure no other software is connected to it: a wand takes one connection at a time."),
                     qsTr("In Reader settings, choose FEIG network reader, enter the address and port, save, and press Test on the ribbon.")],
             more: [{heading: qsTr("Using the wand"), body: qsTr("For Retagger, hold the wand on the tag until the chime: writing takes a moment longer than reading. If it slips off part way, put it back on the same tag and Retagger finishes the conversion. For Inventory and Shelf Order, sweep it along the shelf: each tag is read once, and repeats are ignored.")}]},

            {id: "koha", title: qsTr("Setting up Koha"), icon: "qrc:/icons/color/koha-settings.svg",
             summary: qsTr("Signing in with your Koha account, and the RFID plugin for Staff Circ."),
             about: [qsTr("Inventory, Shelf Order and Spine Labels need Koha; Tag Writer and Staff Circ can use it. You sign in once with your own Koha staff account, as in the staff interface, and every module uses that session. STACKS only reads from Koha, unless you turn on Last seen updates in Inventory rules.")],
             settings: [{name: qsTr("Koha staff address"), text: qsTr("the address of Koha's staff interface, such as https://koha-staff.example.org. Change… in the sign-in window changes it too.")},
                        {name: qsTr("Sign in to Koha"), text: qsTr("at the top right of a module, on the start screen, or when something first needs Koha: your Koha username and password, and a two-factor code if your account uses one. They're only sent to your Koha, over https, and never saved.")},
                        {name: qsTr("Sign out"), text: qsTr("under your name, in the same places. Closing STACKS signs you out of it too, and Koha ends a session that's idle for its own timeout; STACKS then asks you to sign in again.")}],
             setup: [qsTr("Open Koha settings, enter the staff address, and press Save and sign in."),
                     qsTr("Each account needs Koha's catalogue permission. For Last seen updates in Inventory, it also needs edit_items."),
                     qsTr("STACKS signs in with a Koha username and password. If a firewall such as Cloudflare stops that, or your library uses single sign-on, sign in on Koha's own page: it opens by itself when it's needed, or choose Use Koha's own page…"),
                     qsTr("For Staff Circ, also install ByWater Solutions' RFID plugin (koha-plugin-rfid) in Koha under Administration → Plugins, and enable it.")],
             more: []},

            {id: "staffcirc", title: qsTr("Staff Circ"), icon: "qrc:/staffcirc.svg",
             summary: qsTr("The reader as Koha's RFID pad for checking items in and out."),
             about: [qsTr("Staff Circ makes the reader the RFID pad of Koha's staff interface, through ByWater Solutions' Koha RFID plugin. You check items in and out in Koha as usual: Koha reads the barcodes of the items on the reader, and STACKS turns each item's security (AFI) off when Koha checks it out and on when Koha checks it in."),
                     qsTr("On the reader lists the items on the reader with their security and, while you're signed in to Koha in STACKS, whether Koha really checked each one out or in. Keep Staff Circ open while you work in Koha: Koha only finds the reader while it is.")],
             settings: [{name: qsTr("Rewrite older tags"), text: qsTr("on the page, off by default: rewrites ITG 16, Tech Logic, 3M, Danish and plain-text tags as ISO 28560-2 as soon as they're read, before Koha sees their barcodes. Rewrites are saved in retag-log.csv.")},
                        {name: qsTr("Koha settings"), text: qsTr("the staff address may use the reader without asking, and signing in lets Staff Circ check Koha's answer.")},
                        {name: qsTr("ISO output"), text: qsTr("the AFI for items in the library, set at check in, and on loan, set at check out (3M, ITG 16 and Tech Logic tags keep their own); the owner institution goes on rewritten tags.")},
                        {name: qsTr("Tag formats"), text: qsTr("which older formats Rewrite older tags reads, and the barcode rules.")},
                        {name: qsTr("Forget"), text: qsTr("on the Koha card: ask again before other sites you allowed use the reader.")},
                        {name: qsTr("Reader settings and Sounds"), text: qsTr("as for every module.")}],
             setup: [qsTr("Connect the reader: see <a href=\"#feusb\">USB readers and feusb.dll</a>."),
                     qsTr("Enter Koha's address, sign in, and install the RFID plugin: see <a href=\"#koha\">Setting up Koha</a>."),
                     qsTr("Close any other RFID staff program. STACKS answers on this computer only, on 127.0.0.1 port 4039, where the plugin looks for MK Solutions' StaffStation."),
                     qsTr("Open Staff Circ, then open Check out or Check in in Koha, or reload it. If Staff Circ asks whether the site may use the reader, Allow it and reload the page. If the browser asks whether the site may use apps or devices on this computer, allow that too.")],
             more: [{heading: qsTr("Security"), body: qsTr("Checking in sets the AFI for items in the library and checking out the AFI for items on loan. Tags that still use 3M's values (D7 and DA) keep them, and tags still in ITG 16's or Tech Logic's format get their own: 01 for security on and 00 for off. An item with several tags, such as a case and its disc, changes on all of them. A change that fails shows in red with a sound: that item's security is as it was, so fix it before the item leaves.")},
                    {heading: qsTr("Koha's answer"), body: qsTr("Koha's plugin turns security off before Koha checks an item out, and checks the item out even when its security didn't change. So, a couple of seconds after each change, STACKS asks Koha whether the item really was checked out or in. Checked out and Checked in mean all is well. Not checked out, with a sound, means the item has no security but isn't on loan, for example because Koha refused the checkout: turn its security back on with Manual security toggle. Still checked out means Koha didn't check it in.")},
                    {heading: qsTr("Manual security toggle"), body: qsTr("Opens a window for turning security on or off by hand, without checking anything in or out. While it's open, Koha can't see the reader. Items that were on the reader meanwhile stay hidden from Koha until you lift them off, so closing the window doesn't check them in or out.")}]},

            {id: "writer", title: qsTr("Tag Writer"), icon: "qrc:/writer.svg",
             summary: qsTr("Put barcodes on new tags."),
             about: [qsTr("Tag Writer puts barcodes on new tags. Scan or type an item's barcode (Ctrl+B goes to the box; a USB barcode scanner works), then place the item's tag on the reader. The barcode is written in ISO 28560-2 format, read back to check it, and listed with a chime. Every tag written is saved in tag-writer-log.csv."),
                     qsTr("A blank tag is written straight away. A tag that already holds data is left alone and shown, with Overwrite to replace it. Tag Writer only writes while a single tag is on the reader, so a barcode can't land on the wrong item in a stack.")],
             settings: [{name: qsTr("Look up in Koha"), text: qsTr("on the ribbon, or Look up items in Koha on the page, off by default: shows each barcode's title and call number before its tag is written, and warns when Koha doesn't know it or has it as withdrawn, lost or checked out. The tag is written either way.")},
                        {name: qsTr("Tag formats"), text: qsTr("the barcode rules (length, prefix and check digit) a barcode must pass.")},
                        {name: qsTr("ISO output"), text: qsTr("the owner institution written with each barcode, and its security (AFI).")},
                        {name: qsTr("Koha settings"), text: qsTr("the connection the lookup uses.")},
                        {name: qsTr("Reader settings and Sounds"), text: qsTr("as for every module; the short tone plays for a tag that already holds the barcode.")}],
             setup: [qsTr("Connect the reader: see <a href=\"#feusb\">USB readers and feusb.dll</a>."),
                     qsTr("For the Koha lookup, sign in to Koha: see <a href=\"#koha\">Setting up Koha</a>.")],
             more: []},

            {id: "retagger", title: qsTr("Retagger"), icon: "qrc:/retagger.svg",
             summary: qsTr("Rewrite older library tags as ISO 28560-2."),
             about: [qsTr("Retagger rewrites older library tags (ITG 16, Tech Logic, 3M alphanumeric, the Danish data model and plain text) as ISO 28560-2. Place one item on the reader, or hold the wand on its tag, and wait for the chime: Retagger reads the tag, writes the same item ID in ISO format, reads it back to check it, and lists the result. Already ISO plays a short tone; problems buzz and say what went wrong. Every result is saved in retag-log.csv."),
                     qsTr("Each tag is listed once: reading it again does nothing until you clear the list, except after a failure, which is tried again. If an item is lifted while it's being written, put it back and Retagger finishes the conversion.")],
             settings: [{name: qsTr("Write tags"), text: qsTr("on the ribbon, or Write ISO data to tags on the page: when it's off, Retagger only reads, and shows the ID it would write.")},
                        {name: qsTr("Tag formats"), text: qsTr("each older format on or off, ITG 16's header bytes, the Tech Logic layout, and the barcode rules (length, prefix and check digit) an ID must pass to be written.")},
                        {name: qsTr("ISO output"), text: qsTr("the owner institution (ISIL), the security after conversion (in the library, on loan, or as the tag was) and the AFI values for each.")},
                        {name: qsTr("Reader settings and Sounds"), text: qsTr("as for every module.")}],
             setup: [qsTr("Connect the reader: see <a href=\"#feusb\">USB readers and feusb.dll</a> or <a href=\"#wand\">PRH200 wands</a>."),
                     qsTr("Check that the barcode rules in Tag formats fit your barcodes, and that the AFI values in ISO output are what your security gates and returns machine expect."),
                     qsTr("Try a few known items with Write tags off, and check that the IDs match their barcodes. Then turn it on.")],
             more: []},

            {id: "labels", title: qsTr("Spine Labels"), icon: "qrc:/spinelabels.svg",
             summary: qsTr("Print spine labels from Koha with your branches' templates."),
             about: [qsTr("Spine Labels (which was Chiroprinter) prints spine labels. Scan a batch of barcodes (Ctrl+L goes to the box): each is looked up in Koha and offered its branch's matching templates. Review labels shows each label at its real proportions for last edits, and Print (Ctrl+P) sends the batch to the printer, one label per page. It doesn't use the reader."),
                     qsTr("Templates belong to branches. A template lays out the label line by line from fixed text and Koha fields, each with its own font, size and capitalisation, and its rules decide which items it's offered for. Import and Export templates share them with other computers, and with Chiroprinter.")],
             settings: [{name: qsTr("Print settings"), text: qsTr("the measurement units, the label size new templates start from, the preferred printer, whether the Windows print dialog opens, and whether the printer's margins are used.")},
                        {name: qsTr("Item lookup"), text: qsTr("Koha's REST API with the Koha settings, or SIP2: server, port, institution code, username, password, TLS (on by default; without it the password crosses the network unencrypted) and checksums. The SIP password is kept in Windows Credential Manager, only sent to the server and user it was saved for, and Forget password removes it.")},
                        {name: qsTr("Title words"), text: qsTr("the words First word of title skips, such as a, an and the.")},
                        {name: qsTr("Auto-Query"), text: qsTr("on the Scan page: looks each barcode up as it's added.")},
                        {name: qsTr("Branches and Templates"), text: qsTr("on the page: each branch's code, and its templates' size, lines and matching rules.")}],
             setup: [qsTr("Sign in to Koha with an account that has the catalogue permission: see <a href=\"#koha\">Setting up Koha</a>. Or choose SIP2 in Item lookup."),
                     qsTr("In Print settings, choose the printer and the label size."),
                     qsTr("On Branches, add each branch by the exact library code Koha gives as an item's home library."),
                     qsTr("On Templates, choose a branch and New template: set the size, add the lines, and add the rules for the items it's for. Or Import templates from another computer or Chiroprinter.")],
             more: []},

            {id: "selfcheck", title: qsTr("Self Check"), icon: "qrc:/selfcheck.svg",
             summary: qsTr("A self-checkout kiosk for patrons, with Koha's SIP2 server, receipts, events and a screensaver."),
             about: [qsTr("Start Kiosk Mode fills the screen with Self Check for patrons. They sign in with their library card (scanned, or typed on the screen) and their PIN, then check items out on the reader, which turns each one's security off, or with a barcode scanner. My account shows their loans, which they can renew, holds ready to pick up, and fines. When they're done they choose a printed or emailed receipt, or none; a session nobody touches asks if they're still there, then signs them out without a receipt."),
                     qsTr("While nobody is signed in, the screen lists the library's upcoming events from its RSS feed, with pictures; a tap opens an event in full. After a few idle minutes a screensaver shows the events as a slideshow, or the pictures in a folder."),
                     qsTr("Kiosk Mode leaves nothing else within reach: no window, menu, key or shortcut works. On Windows the Start menu, Alt+Tab, Task Manager and swipes in from a touchscreen's edges are blocked, and the screen stays on and the computer doesn't sleep. Windows+L, Ctrl+Alt+Delete's Lock, Switch user, Sign out, Change password and Task Manager, and three- and four-finger swipes can only be turned off with Windows' own settings, for the Windows user (Switch user and edge swipes for the whole computer), with administrator permission: do it on the Kiosk page of Self Check Settings, which can restore them too. Staff leave with the exit keys (Ctrl+Alt+F2 unless you change them), which only ask for the staff PIN; five wrong PINs lock it for a minute."),
                     qsTr("Every kiosk logs what it does, item by item but never by patron: no card, name or PIN goes into the log. Kiosk Stats totals it over any days, by hour, day, week or month, as figures, a chart and a table; Export saves the report as CSV for Excel, and Email report sends it to staff.")],
             settings: [{name: qsTr("Kiosk"), text: qsTr("your library's name and logo for the top of the screen (the logo is shown at a set height, so square and wide logos both fit), the heading and welcome, the kiosk's name for its reports, whether patrons enter a PIN, how long before an idle session ends, the exit keys and the staff PIN. On Windows, it also turns the Windows key's shortcuts (Windows+L too), Ctrl+Alt+Delete's Lock, Switch user, Sign out, Change password and Task Manager, and touchscreen swipes from the edges and with three or four fingers off, or restores them; Windows asks for administrator permission.")},
                        {name: qsTr("SIP2"), text: qsTr("Koha's SIP2 server, port, institution, username, password, location (the branch Koha checks items out at), TLS and checksums. The password is kept in Windows Credential Manager.")},
                        {name: qsTr("Email"), text: qsTr("the mail server receipts and reports go through: address, security, port, login and the From address. Its password is kept in Windows Credential Manager too.")},
                        {name: qsTr("Receipts"), text: qsTr("printed receipts, the printer and whether the logo goes at the top, emailed receipts and their subject, and text for the top and bottom. A printed receipt is only as long as its text. Receipts show the last four characters of the card, never the patron's name.")},
                        {name: qsTr("Events and screensaver"), text: qsTr("the events feed's address, which branches to show and how many days ahead, and the screensaver: after how long, the events or a folder of pictures, and how long each slide shows.")},
                        {name: qsTr("Reports"), text: qsTr("report emails: to whom, daily, weekly or monthly, and at what hour. They're sent while STACKS is open; one missed while it was closed goes when it opens again.")}],
             setup: [qsTr("In Koha, make a patron for the kiosk with the circulate permission, and add it to Koha's SIP2 configuration as an account with its branch as institution."),
                     qsTr("In Self Check Settings, set the SIP2 server and test it, then set the staff PIN on the Kiosk page. Kiosk Mode won't start without both. On Windows, also turn the Windows key's shortcuts, Ctrl+Alt+Delete's options and touch gestures off there."),
                     qsTr("Optionally, set up the mail server for emailed receipts and reports, and the events feed."),
                     qsTr("Connect the reader (see <a href=\"#feusb\">USB readers and feusb.dll</a>) and the barcode scanner, then Start Kiosk Mode.")],
             more: []},

            {id: "inspector", title: qsTr("Inspector"), icon: "qrc:/inspector.svg",
             summary: qsTr("See everything on a tag without changing it."),
             about: [qsTr("Inspector reads a tag in full and changes nothing: the chip and its maker, the DSFID and AFI (security) bytes, every block with its lock state, and the fields of its data format with the bytes each one comes from. Each tag is read when it's placed on the reader; Read again (F5) reads them once more."),
                     qsTr("Copy puts a tag's details on the clipboard as text, and Save all (Ctrl+E) writes every tag read this session to a text file: the easiest way to share a tag from a system STACKS doesn't know yet.")],
             settings: [{name: qsTr("Tag formats"), text: qsTr("the formats and barcode rules it decodes with, the same as Retagger's.")},
                        {name: qsTr("Reader settings"), text: qsTr("as for every module.")}],
             setup: [qsTr("Connect the reader: see <a href=\"#feusb\">USB readers and feusb.dll</a> or <a href=\"#wand\">PRH200 wands</a>.")],
             more: []},

            {id: "inventory", title: qsTr("Inventory"), icon: "qrc:/inventory.svg",
             summary: qsTr("Check the shelves against a list from Koha."),
             about: [qsTr("New inventory (Ctrl+N) pulls a list of items from Koha once: a library, one or more shelving locations, and optionally a collection, an item type and a call number range. Then every scan is checked against it without asking Koha again. Items on the list tick, problem items buzz, and items that aren't in the report play a single tone. Scans are saved as they happen, so you can close STACKS and carry on later."),
                     qsTr("Missing lists the items not yet scanned, in shelf order; Problems, scanned items whose Koha status needs attention or whose tag says on loan though Koha says they aren't checked out; Not in report, scanned items from somewhere else. Checked-out, lost and withdrawn items aren't expected on the shelf, so they're never missing. Save reports writes the missing items, the problems and every scan as CSV files.")],
             settings: [{name: qsTr("Inventory rules"), text: qsTr("which Koha statuses count as problems (withdrawn, lost, checked out, damaged, not for loan, restricted, at another library, outside the call number range, away from its permanent location), the security check, a tick for each item found, and Last seen updates.")},
                        {name: qsTr("Koha settings"), text: qsTr("the connection the list is pulled with.")},
                        {name: qsTr("ISO output"), text: qsTr("the on-loan AFI the security check looks for, with C2, DA, 9D and 91, and 00 on ITG 16 and Tech Logic tags.")},
                        {name: qsTr("Tag formats"), text: qsTr("the formats and barcode rules tags are read with.")},
                        {name: qsTr("Reader settings and Sounds"), text: qsTr("as for every module.")}],
             setup: [qsTr("Sign in to Koha: see <a href=\"#koha\">Setting up Koha</a>. Last seen updates also need the edit_items permission."),
                     qsTr("Connect the reader or wand: see <a href=\"#wand\">PRH200 wands</a> or <a href=\"#feusb\">USB readers and feusb.dll</a>."),
                     qsTr("Check Inventory rules, then use New inventory and Pull report. Large reports take a few minutes.")],
             more: [{heading: qsTr("Last seen in Koha"), body: qsTr("Inventory rules can update each scanned item's Last seen date in Koha, the one change STACKS ever makes there. Items are updated one at a time while you carry on scanning. Koha's API erases an item's extra 952 subfields when it changes the item, so items with any are skipped, and the scanned report says why. If updates stop, Try again carries on.")}]},

            {id: "shelforder", title: qsTr("Shelf Order"), icon: "qrc:/shelforder.svg",
             summary: qsTr("Find items out of call number order."),
             about: [qsTr("Shelf Order checks that items stand in call number order. New report pulls the call numbers of the shelves you're checking, with the same choices as an inventory, and keeps its own report. Then sweep the wand along the shelves: items in order tick, and an item out of place buzzes and says where it belongs. Nothing is written to the tags or to Koha."),
                     qsTr("Tags read in the same moment are taken in either order, and items with the same call number are in order whichever way round they stand. Start a New sweep for each run of shelves you scan in one go.")],
             settings: [{name: qsTr("Sweeping left to right or right to left"), text: qsTr("on the page: right to left when call numbers go down the way you sweep.")},
                        {name: qsTr("Koha settings"), text: qsTr("the connection the report is pulled with.")},
                        {name: qsTr("Tag formats"), text: qsTr("the formats and barcode rules tags are read with.")},
                        {name: qsTr("Reader settings and Sounds"), text: qsTr("as for every module.")}],
             setup: [qsTr("Sign in to Koha: see <a href=\"#koha\">Setting up Koha</a>."),
                     qsTr("Connect the wand: see <a href=\"#wand\">PRH200 wands</a>."),
                     qsTr("Use New report and Pull report for the shelves you're checking.")],
             more: []},

            {id: "shortcuts", title: qsTr("Keyboard shortcuts"), icon: "qrc:/icons/color/help.svg",
             summary: qsTr("Keys for the modules and their commands."),
             about: [], settings: [], setup: [], more: [],
             keys: [[qsTr("Alt+1 to Alt+7"), qsTr("Open Retagger, Inventory, Shelf Order, Inspector, Tag Writer, Staff Circ or Spine Labels")],
                    [qsTr("Alt+Left"), qsTr("Back to the start screen; in Help, back to the contents")],
                    [qsTr("Ctrl+R"), qsTr("Connect to the reader or disconnect")],
                    [qsTr("Ctrl+N"), qsTr("New inventory or shelf report")],
                    [qsTr("Ctrl+B"), qsTr("Type a barcode (Inventory, Shelf Order, Tag Writer)")],
                    [qsTr("Ctrl+F"), qsTr("Filter the lists (Inventory, Shelf Order)")],
                    [qsTr("Ctrl+E"), qsTr("Export the list you're looking at (Inventory, Shelf Order) or save all tags (Inspector)")],
                    [qsTr("F5"), qsTr("Read the tags on the reader again (Inspector)")],
                    [qsTr("Ctrl+L"), qsTr("Go to the barcode box (Spine Labels)")],
                    [qsTr("Ctrl+P"), qsTr("Print the reviewed labels (Spine Labels)")],
                    [qsTr("Ctrl+,"), qsTr("Open all the settings")],
                    [qsTr("Ctrl+PgUp, Ctrl+PgDn"), qsTr("Previous or next settings page")],
                    [qsTr("Ctrl+1 to Ctrl+9"), qsTr("Simulated tags (simulated reader only)")],
                    [qsTr("Ctrl+0"), qsTr("Take all simulated tags away")],
                    [qsTr("F1"), qsTr("Open Help")],
                    [qsTr("F11"), qsTr("Full screen, or back to a window")],
                    [qsTr("Ctrl+Q"), qsTr("Quit")]]},

            {id: "themes", title: qsTr("Themes"), icon: "qrc:/icons/color/appearance.svg",
             summary: qsTr("Choose the colours, or make your own theme."),
             about: [qsTr("Appearance chooses the colours. Match Windows, the default, follows Windows' light or dark mode, and there are a dozen other themes. STACKS darkens or lightens text and accents a little where they'd be hard to read.")],
             settings: [{name: qsTr("Theme"), text: qsTr("click one to use it.")},
                        {name: qsTr("Create custom theme"), text: qsTr("pick every colour yourself, starting from any theme; the window shows it as you go.")},
                        {name: qsTr("Import theme and Export theme"), text: qsTr("copy a custom theme between computers.")}],
             setup: [],
             more: [{heading: qsTr("theme.xml"), body: qsTr("A custom theme is saved as theme.xml in the STACKS data folder. To use it on another computer, export it and import it there, or copy theme.xml into that computer's data folder.")}]}
        ]

        Shortcut {
            sequences: ["Alt+Left", "Backspace"]
            enabled: helpDialog.opened && helpDialog.topic !== ""
            onActivated: helpDialog.show("")
        }

        contentItem: ScrollView {
            id: helpScroll
            leftPadding: 14
            rightPadding: 18
            topPadding: 4
            bottomPadding: 8
            ScrollBar.vertical.policy: ScrollBar.AlwaysOn
            contentWidth: availableWidth
            clip: true

            ColumnLayout {
                width: helpScroll.availableWidth
                spacing: 0

                // ---- Table of contents ----
                ColumnLayout {
                    objectName: "helpContents"
                    visible: helpDialog.topic === ""
                    Layout.fillWidth: true
                    spacing: 4
                    Repeater {
                        model: helpDialog.groups
                        delegate: ColumnLayout {
                            id: group
                            required property var modelData
                            required property int index
                            Layout.fillWidth: true
                            Layout.topMargin: index > 0 ? 12 : 0
                            spacing: 2
                            Label {
                                text: group.modelData.title
                                font.bold: true
                                color: win.secondaryColor
                                Layout.bottomMargin: 2
                            }
                            Repeater {
                                model: group.modelData.ids
                                delegate: AbstractButton {
                                    id: helpEntry
                                    required property string modelData
                                    readonly property var section: helpDialog.sections.find(item => item.id === modelData)
                                    objectName: "help-" + modelData
                                    Layout.fillWidth: true
                                    implicitHeight: entryRow.implicitHeight + 12
                                    padding: 6
                                    Accessible.role: Accessible.Link
                                    Accessible.name: section.title
                                    onClicked: helpDialog.show(modelData)
                                    background: Rectangle {
                                        radius: 4
                                        color: helpEntry.down ? Qt.alpha(win.colors.text, 0.08)
                                             : helpEntry.hovered || helpEntry.visualFocus ? Qt.alpha(win.colors.text, 0.05) : "transparent"
                                    }
                                    contentItem: RowLayout {
                                        id: entryRow
                                        spacing: 12
                                        Image {
                                            Layout.preferredWidth: 28
                                            Layout.preferredHeight: 28
                                            sourceSize: Qt.size(56, 56)
                                            fillMode: Image.PreserveAspectFit
                                            source: helpEntry.section.icon
                                        }
                                        ColumnLayout {
                                            Layout.fillWidth: true
                                            spacing: 0
                                            Label {
                                                text: helpEntry.section.title
                                                color: win.selectionColor
                                                font.weight: Font.DemiBold
                                            }
                                            Label {
                                                Layout.fillWidth: true
                                                text: helpEntry.section.summary
                                                color: win.secondaryColor
                                                wrapMode: Text.Wrap
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                // ---- One topic ----
                ColumnLayout {
                    id: topicPage
                    objectName: "helpTopic"
                    visible: helpDialog.current !== null
                    Layout.fillWidth: true
                    spacing: 8
                    readonly property var section: helpDialog.current || ({about: [], settings: [], setup: [], more: []})

                    Button {
                        objectName: "helpBack"
                        flat: true
                        leftPadding: 6
                        icon.source: "qrc:/icons/back.svg"
                        icon.color: win.selectionColor
                        text: qsTr("Contents")
                        Accessible.name: qsTr("Back to the contents")
                        onClicked: helpDialog.show("")
                    }
                    RowLayout {
                        spacing: 10
                        Layout.bottomMargin: 2
                        Image {
                            Layout.preferredWidth: 32
                            Layout.preferredHeight: 32
                            sourceSize: Qt.size(64, 64)
                            fillMode: Image.PreserveAspectFit
                            source: topicPage.section.icon || ""
                        }
                        Label {
                            objectName: "helpTopicTitle"
                            text: topicPage.section.title || ""
                            font.pixelSize: 20
                            font.weight: Font.DemiBold
                        }
                    }
                    Repeater {
                        model: topicPage.section.about
                        delegate: HelpText { required property string modelData; text: modelData }
                    }

                    HelpHeading { text: qsTr("Settings"); visible: topicPage.section.settings.length > 0 }
                    Repeater {
                        model: topicPage.section.settings
                        delegate: HelpText {
                            required property var modelData
                            leftPadding: 14
                            text: "•  <b>" + modelData.name + "</b>: " + modelData.text
                        }
                    }

                    HelpHeading { text: qsTr("Setting up"); visible: topicPage.section.setup.length > 0 }
                    Repeater {
                        model: topicPage.section.setup
                        delegate: HelpText {
                            required property string modelData
                            required property int index
                            leftPadding: 14
                            text: (index + 1) + ".  " + modelData
                        }
                    }

                    Repeater {
                        model: topicPage.section.more
                        delegate: ColumnLayout {
                            id: moreBlock
                            required property var modelData
                            Layout.fillWidth: true
                            spacing: 8
                            HelpHeading { text: moreBlock.modelData.heading }
                            HelpText { text: moreBlock.modelData.body }
                        }
                    }

                    GridLayout {
                        objectName: "helpKeys"
                        visible: (topicPage.section.keys || []).length > 0
                        Layout.fillWidth: true
                        columns: 2
                        columnSpacing: 18
                        rowSpacing: 6
                        Repeater {
                            model: (topicPage.section.keys || []).reduce((all, row) => all.concat(row), [])
                            delegate: Label {
                                required property string modelData
                                required property int index
                                Layout.fillWidth: index % 2 === 1
                                text: modelData
                                font.weight: index % 2 === 0 ? Font.DemiBold : Font.Normal
                                wrapMode: Text.Wrap
                            }
                        }
                    }
                }
            }
        }
    }

    // Help's text: links ("#topic") open that topic; https:// links open in the browser.
    component HelpText: Label {
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        textFormat: Text.StyledText
        linkColor: win.selectionColor
        color: win.colors.text
        onLinkActivated: link => helpDialog.follow(link)
        HoverHandler {
            enabled: parent.hoveredLink.length > 0
            cursorShape: Qt.PointingHandCursor
        }
    }
    component HelpHeading: Label {
        Layout.fillWidth: true
        Layout.topMargin: 8
        font.bold: true
        font.pixelSize: 15
    }
}
