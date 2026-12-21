// Self Check's settings, one page each, for the Self Check settings window
// (Main.qml shows them in Loaders, as Spine Labels' pages).
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts

Item {
    id: page
    required property var app
    readonly property var selfCheck: backend.selfCheck
    readonly property var colors: backend.colors

    // The settings saved, the page's own changes over them.
    function save(changes) {
        return selfCheck.saveSettings(changes)
    }

    // The status line every page ends with: what was saved, a test's answer.
    component StatusLine: Caption {
        Layout.fillWidth: true
        text: page.selfCheck.status
        visible: text.length > 0
        color: page.selfCheck.testing ? page.colors.secondary : page.colors.text
    }
    component Buttons: RowLayout {
        id: buttons
        default property alias extra: extraButtons.data
        signal saveClicked()
        property string saveName
        Layout.fillWidth: true
        RowLayout { id: extraButtons }
        Item { Layout.fillWidth: true }
        Button { text: qsTr("Close"); onClicked: page.app.closeSelfCheckSettings() }
        PrimaryButton { objectName: buttons.saveName; text: qsTr("Save"); onClicked: buttons.saveClicked() }
    }
    component StoreCaption: Caption {
        property string what
        Layout.fillWidth: true
        text: (Qt.platform.os === "windows"
               ? qsTr("The %1 is kept in Windows Credential Manager, encrypted for your Windows account, and never in STACKS's files.").arg(what)
               : qsTr("The %1 is kept in your keyring, and never in STACKS's files.").arg(what))
              + " " + qsTr("Leave it blank to keep the saved one; it's only sent to the server and username it was saved for.")
    }

    // ---- Kiosk --------------------------------------------------------------
    readonly property Component kioskPage: Component {
        ScrollView {
            contentWidth: availableWidth
            clip: true
            ColumnLayout {
                id: kioskEditor
                width: parent ? parent.width : 0
                spacing: 10
                Component.onCompleted: load()
                function load() {
                    const s = page.selfCheck.settings
                    libraryName.text = s.libraryName
                    kioskName.text = s.kioskName
                    kioskTitle.text = s.title
                    welcome.text = s.welcome
                    requirePin.checked = s.requirePin
                    sessionTimeout.value = s.sessionTimeout
                    exitKeys.text = s.exitKeys
                    newPin.clear()
                    newPinAgain.clear()
                }
                function save() {
                    page.save({libraryName: libraryName.text, kioskName: kioskName.text, title: kioskTitle.text, welcome: welcome.text,
                               requirePin: requirePin.checked, sessionTimeout: sessionTimeout.value,
                               exitKeys: exitKeys.text})
                }
                Caption {
                    Layout.fillWidth: true
                    text: qsTr("Start Kiosk Mode fills the screen with Self Check. Patrons sign in with their library card, check items out on the reader or with a barcode scanner, see their account and take a receipt. Nothing else on the computer can be reached until staff leave with the exit keys and the staff PIN.")
                }
                SettingsGroup {
                    title: qsTr("Your library")
                    GridLayout {
                        columns: 2
                        columnSpacing: 12
                        rowSpacing: 8
                        Layout.fillWidth: true
                        Label { text: qsTr("Library name") }
                        TextField { id: libraryName; objectName: "libraryName"; Layout.fillWidth: true; Accessible.name: qsTr("Library name") }
                        Label { text: qsTr("Logo"); Layout.alignment: Qt.AlignTop; Layout.topMargin: 6 }
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 10
                            // As the kiosk shows it: always this high, as wide as it is.
                            Rectangle {
                                Layout.preferredWidth: Math.max(120, settingsLogo.implicitWidth + 16)
                                Layout.preferredHeight: 64
                                radius: 6
                                color: page.colors.background
                                border.color: page.colors.grid
                                LogoImage {
                                    id: settingsLogo
                                    objectName: "settingsLogo"
                                    anchors.centerIn: parent
                                    width: implicitWidth
                                    height: implicitHeight
                                    source: page.selfCheck.logo
                                    logoHeight: 48
                                    maxWidth: 360
                                }
                                Caption {
                                    anchors.centerIn: parent
                                    visible: !settingsLogo.loaded
                                    text: qsTr("No logo")
                                }
                            }
                            Button { objectName: "chooseLogo"; text: qsTr("Choose…"); onClicked: logoDialog.open() }
                            Button {
                                visible: page.selfCheck.logo.toString().length > 0
                                text: qsTr("Remove")
                                onClicked: page.selfCheck.removeLogo()
                            }
                        }
                    }
                    Caption { Layout.fillWidth: true; text: qsTr("The name and logo head the kiosk's screen. The logo is always shown at the same height and as wide as its shape, so square and wide logos both fit; one with a clear background looks best. STACKS keeps its own copy.") }
                    FileDialog {
                        id: logoDialog
                        title: qsTr("Choose your library's logo")
                        nameFilters: [qsTr("Pictures (*.png *.jpg *.jpeg *.svg *.webp *.bmp *.gif)")]
                        onAccepted: page.selfCheck.setLogo(selectedFile)
                    }
                }
                SettingsGroup {
                    title: qsTr("The screen")
                    GridLayout {
                        columns: 2
                        columnSpacing: 12
                        rowSpacing: 8
                        Layout.fillWidth: true
                        Label { text: qsTr("Heading") }
                        TextField { id: kioskTitle; objectName: "kioskTitle"; Layout.fillWidth: true; Accessible.name: qsTr("Heading") }
                        Label { text: qsTr("Welcome") }
                        TextField { id: welcome; Layout.fillWidth: true; Accessible.name: qsTr("Welcome") }
                        Label { text: qsTr("Kiosk name") }
                        TextField {
                            id: kioskName
                            objectName: "kioskName"
                            Layout.fillWidth: true
                            placeholderText: page.selfCheck.kioskName
                            Accessible.name: qsTr("Kiosk name")
                        }
                    }
                    Caption { Layout.fillWidth: true; text: qsTr("The kiosk name tells this kiosk's reports from the others'. Leave it empty to use the computer's name.") }
                }
                SettingsGroup {
                    title: qsTr("Patrons")
                    CheckBox { id: requirePin; objectName: "requirePin"; text: qsTr("Ask for the patron's PIN after their card") }
                    RowLayout {
                        spacing: 8
                        Label { text: qsTr("Sign out after") }
                        SpinBox { id: sessionTimeout; from: 20; to: 900; stepSize: 10; editable: true; Accessible.name: qsTr("Session timeout in seconds") }
                        Label { text: qsTr("seconds without a touch") }
                    }
                    Caption { Layout.fillWidth: true; text: qsTr("Patrons are asked if they're still there first. A session that times out ends without a receipt, so none is left for the next person.") }
                }
                SettingsGroup {
                    title: qsTr("Leaving the kiosk")
                    GridLayout {
                        columns: 2
                        columnSpacing: 12
                        rowSpacing: 8
                        Layout.fillWidth: true
                        Label { text: qsTr("Exit keys") }
                        TextField {
                            id: exitKeys
                            objectName: "exitKeys"
                            Layout.fillWidth: true
                            placeholderText: "Ctrl+Alt+F2"
                            Accessible.name: qsTr("Exit keys")
                            // Pressing a combination writes it in.
                            Keys.onPressed: event => {
                                if (event.modifiers & (Qt.ControlModifier | Qt.AltModifier)) {
                                    const keys = page.selfCheck.keyText(event.key, event.modifiers)
                                    if (keys.length > 0) {
                                        text = keys
                                        event.accepted = true
                                    }
                                }
                            }
                        }
                    }
                    Caption {
                        Layout.fillWidth: true
                        text: qsTr("Press the keys in the box to set them. They only open the staff PIN prompt: the kiosk closes only for the right PIN.")
                              + (Qt.platform.os === "windows" ? "" : " " + qsTr("On Linux, Ctrl+Alt+F1 to F12 switch consoles before STACKS sees them: choose another combination there."))
                    }
                    Label {
                        Layout.fillWidth: true
                        text: page.selfCheck.staffPinSet ? qsTr("A staff PIN is set. Enter a new one twice to change it.")
                                                         : qsTr("Set a staff PIN: the kiosk won't start without one.")
                        color: page.selfCheck.staffPinSet ? page.colors.text : page.colors.edit
                        wrapMode: Text.Wrap
                    }
                    RowLayout {
                        spacing: 8
                        TextField {
                            id: newPin
                            objectName: "staffPin"
                            Layout.preferredWidth: 150
                            echoMode: TextInput.Password
                            inputMethodHints: Qt.ImhDigitsOnly
                            validator: RegularExpressionValidator { regularExpression: /[0-9]{0,12}/ }
                            placeholderText: qsTr("Staff PIN")
                            Accessible.name: qsTr("New staff PIN")
                        }
                        TextField {
                            id: newPinAgain
                            objectName: "staffPinAgain"
                            Layout.preferredWidth: 150
                            echoMode: TextInput.Password
                            inputMethodHints: Qt.ImhDigitsOnly
                            validator: RegularExpressionValidator { regularExpression: /[0-9]{0,12}/ }
                            placeholderText: qsTr("Again")
                            Accessible.name: qsTr("The new staff PIN again")
                        }
                        Button {
                            objectName: "setStaffPin"
                            text: qsTr("Set PIN")
                            enabled: newPin.text.length > 0
                            onClicked: {
                                if (newPin.text !== newPinAgain.text) {
                                    mismatch.visible = true
                                    return
                                }
                                mismatch.visible = false
                                if (page.selfCheck.setStaffPin(newPin.text)) {
                                    newPin.clear()
                                    newPinAgain.clear()
                                }
                            }
                        }
                    }
                    Caption { id: mismatch; visible: false; color: page.colors.remove; text: qsTr("The two PINs aren't the same.") }
                    Caption { Layout.fillWidth: true; text: qsTr("4 to 12 digits. Only a salted hash of it is saved.") }
                    Caption {
                        Layout.fillWidth: true
                        visible: Qt.platform.os === "windows"
                        text: qsTr("While the kiosk runs, STACKS blocks the Windows key, Alt+Tab, Alt+Esc, Ctrl+Esc, Ctrl+Shift+Esc and Alt+F4, and swipes in from a touchscreen's edges.")
                    }
                }
                SettingsGroup {
                    id: windowsOptions
                    readonly property int off: page.selfCheck.windowsOptionsOff
                    readonly property int all: page.selfCheck.windowsOptionsAll
                    title: qsTr("Windows key, Ctrl+Alt+Delete and touch gestures")
                    visible: Qt.platform.os === "windows"
                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        color: windowsOptions.off === windowsOptions.all ? page.colors.text : page.colors.edit
                        text: windowsOptions.off === windowsOptions.all
                              ? qsTr("Off: the Windows key's shortcuts (Windows+L too) do nothing, Ctrl+Alt+Delete offers no Lock, Switch user, Sign out, Change password or Task Manager, and the touchscreen takes no swipes from the edges or with three or four fingers.")
                              : windowsOptions.off === 0
                                ? qsTr("On: Windows+L locks the computer even in the kiosk, Ctrl+Alt+Delete offers Lock, Switch user, Sign out, Change password and Task Manager, and swipes with three or four fingers on a touchscreen can leave the kiosk.")
                                : qsTr("Some are off and some aren't: turn them all off, or restore them all.")
                    }
                    RowLayout {
                        spacing: 8
                        Button {
                            objectName: "windowsOptionsOff"
                            text: qsTr("Turn them off")
                            enabled: windowsOptions.off !== windowsOptions.all
                            onClicked: page.selfCheck.setWindowsOptionsOff(true)
                        }
                        Button {
                            objectName: "windowsOptionsRestore"
                            text: qsTr("Restore them")
                            enabled: windowsOptions.off > 0
                            onClicked: page.selfCheck.setWindowsOptionsOff(false)
                        }
                    }
                    Caption {
                        Layout.fillWidth: true
                        text: qsTr("No program can block Windows+L, Ctrl+Alt+Delete or a touchscreen's three- and four-finger swipes: only Windows' own settings can, and only an administrator can change most of them. So Windows asks for administrator permission (on a standard account, an administrator's name and password), and they stay off, kiosk or not, until you restore them here. Meanwhile nobody can lock the computer, open Task Manager or use the Windows key's shortcuts as this Windows user. Switch user and edge swipes go for every Windows user of this computer, as Windows only offers those for the whole computer; the rest go for this Windows user. Some only take effect once you sign out of Windows and back in, or restart. The power button stays, and doesn't open this Windows session to anyone.")
                    }
                }
                StatusLine {}
                Buttons { saveName: "saveKiosk"; onSaveClicked: kioskEditor.save() }
            }
        }
    }

    // ---- SIP2 ---------------------------------------------------------------
    readonly property Component sipPage: Component {
        ScrollView {
            contentWidth: availableWidth
            clip: true
            ColumnLayout {
                id: sipEditor
                width: parent ? parent.width : 0
                spacing: 10
                Component.onCompleted: load()
                function load() {
                    const s = page.selfCheck.settings.sip
                    host.text = s.host
                    port.value = s.port
                    tls.checked = s.tls
                    checksum.checked = s.checksum
                    institution.text = s.institution
                    username.text = s.username
                    location.text = s.location
                    password.clear()
                }
                function save() {
                    const saved = page.selfCheck.saveSip({host: host.text, port: port.value, tls: tls.checked,
                                                          checksum: checksum.checked, institution: institution.text,
                                                          username: username.text, location: location.text,
                                                          password: password.text})
                    if (saved)
                        password.clear()
                    return saved
                }
                Caption {
                    Layout.fillWidth: true
                    text: qsTr("Self Check signs patrons in, checks items out and renews them through Koha's SIP2 server. Use a SIP account of its own, with the branch this kiosk is at as its location: Koha checks items out there.")
                }
                GridLayout {
                    columns: 2
                    columnSpacing: 12
                    rowSpacing: 8
                    Layout.fillWidth: true
                    Label { text: qsTr("SIP server address") }
                    TextField { id: host; objectName: "selfCheckSipHost"; Layout.fillWidth: true; Accessible.name: qsTr("SIP server address") }
                    Label { text: qsTr("Port") }
                    SpinBox { id: port; from: 1; to: 65535; editable: true; Accessible.name: qsTr("Port")
                              textFromValue: (value, locale) => String(value)
                              valueFromText: (text, locale) => Number(text) }
                    Label { text: qsTr("Institution") }
                    TextField { id: institution; objectName: "selfCheckSipInstitution"; Layout.fillWidth: true; Accessible.name: qsTr("SIP institution") }
                    Label { text: qsTr("Username") }
                    TextField { id: username; objectName: "selfCheckSipUsername"; Layout.fillWidth: true; Accessible.name: qsTr("SIP username") }
                    Label { text: qsTr("Password") }
                    TextField {
                        id: password
                        objectName: "selfCheckSipPassword"
                        Layout.fillWidth: true
                        echoMode: TextInput.Password
                        placeholderText: page.selfCheck.sipPasswordSaved ? qsTr("Saved; leave empty to keep it") : ""
                        Accessible.name: qsTr("SIP password")
                    }
                    Label { text: qsTr("Location") }
                    TextField { id: location; Layout.fillWidth: true; placeholderText: qsTr("Branch code (optional)"); Accessible.name: qsTr("SIP location") }
                }
                CheckBox { id: tls; text: qsTr("Use TLS") }
                Caption {
                    Layout.fillWidth: true
                    visible: !tls.checked
                    color: page.colors.edit
                    text: qsTr("Without TLS, the SIP password and patrons' PINs cross the network unencrypted.")
                }
                CheckBox { id: checksum; text: qsTr("Use SIP checksums") }
                StoreCaption { what: qsTr("password") }
                StatusLine {}
                Buttons {
                    saveName: "saveSelfCheckSip"
                    onSaveClicked: sipEditor.save()
                    Button { text: qsTr("Save and test"); onClicked: { if (sipEditor.save()) page.selfCheck.testSip() } }
                    Button {
                        visible: page.selfCheck.sipPasswordSaved
                        text: qsTr("Forget password")
                        onClicked: { password.clear(); page.selfCheck.forgetSipPassword() }
                    }
                }
            }
        }
    }

    // ---- Email (SMTP) -------------------------------------------------------
    readonly property Component emailPage: Component {
        ScrollView {
            contentWidth: availableWidth
            clip: true
            ColumnLayout {
                id: emailEditor
                width: parent ? parent.width : 0
                spacing: 10
                Component.onCompleted: load()
                function load() {
                    const s = page.selfCheck.settings.smtp
                    host.text = s.host
                    port.value = s.port
                    security.currentIndex = Math.max(0, security.indexOfValue(s.security))
                    username.text = s.username
                    from.text = s.from
                    fromName.text = s.fromName
                    password.clear()
                }
                function save() {
                    const saved = page.selfCheck.saveSmtp({host: host.text, port: port.value, security: security.currentValue,
                                                           username: username.text, from: from.text, fromName: fromName.text,
                                                           password: password.text})
                    if (saved)
                        password.clear()
                    return saved
                }
                Caption {
                    Layout.fillWidth: true
                    text: qsTr("The mail server Self Check sends receipts and report emails through.")
                }
                GridLayout {
                    columns: 2
                    columnSpacing: 12
                    rowSpacing: 8
                    Layout.fillWidth: true
                    Label { text: qsTr("Mail server (SMTP)") }
                    TextField { id: host; objectName: "smtpHost"; Layout.fillWidth: true; placeholderText: "smtp.example.org"; Accessible.name: qsTr("Mail server") }
                    Label { text: qsTr("Security") }
                    ComboBox {
                        id: security
                        Layout.fillWidth: true
                        textRole: "text"
                        valueRole: "value"
                        model: [{value: "starttls", text: qsTr("STARTTLS (usually port 587)")},
                                {value: "tls", text: qsTr("SSL/TLS (usually port 465)")},
                                {value: "none", text: qsTr("None (usually port 25)")}]
                        onActivated: port.value = currentValue === "tls" ? 465 : currentValue === "none" ? 25 : 587
                    }
                    Label { text: qsTr("Port") }
                    SpinBox { id: port; from: 1; to: 65535; editable: true; Accessible.name: qsTr("Port")
                              textFromValue: (value, locale) => String(value)
                              valueFromText: (text, locale) => Number(text) }
                    Label { text: qsTr("Username") }
                    TextField { id: username; Layout.fillWidth: true; placeholderText: qsTr("Empty if the server needs no login"); Accessible.name: qsTr("Mail username") }
                    Label { text: qsTr("Password") }
                    TextField {
                        id: password
                        objectName: "smtpPassword"
                        Layout.fillWidth: true
                        echoMode: TextInput.Password
                        placeholderText: page.selfCheck.smtpPasswordSaved ? qsTr("Saved; leave empty to keep it") : ""
                        Accessible.name: qsTr("Mail password")
                    }
                    Label { text: qsTr("From address") }
                    TextField { id: from; objectName: "smtpFrom"; Layout.fillWidth: true; placeholderText: "library@example.org"; Accessible.name: qsTr("From address") }
                    Label { text: qsTr("From name") }
                    TextField { id: fromName; Layout.fillWidth: true; placeholderText: qsTr("Your library's name"); Accessible.name: qsTr("From name") }
                }
                Caption {
                    Layout.fillWidth: true
                    visible: security.currentValue === "none"
                    color: page.colors.edit
                    text: qsTr("Without STARTTLS or SSL, the password and every email cross the network unencrypted.")
                }
                StoreCaption { what: qsTr("password") }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    TextField { id: testTo; Layout.fillWidth: true; placeholderText: qsTr("Send a test to…"); Accessible.name: qsTr("Test email address") }
                    Button {
                        text: qsTr("Save and send test")
                        enabled: testTo.text.length > 0 && !page.selfCheck.testing
                        onClicked: { if (emailEditor.save()) page.selfCheck.testEmail(testTo.text) }
                    }
                }
                StatusLine {}
                Buttons {
                    saveName: "saveSmtp"
                    onSaveClicked: emailEditor.save()
                    Button {
                        visible: page.selfCheck.smtpPasswordSaved
                        text: qsTr("Forget password")
                        onClicked: { password.clear(); page.selfCheck.forgetSmtpPassword() }
                    }
                }
            }
        }
    }

    // ---- Receipts -----------------------------------------------------------
    readonly property Component receiptsPage: Component {
        ScrollView {
            contentWidth: availableWidth
            clip: true
            ColumnLayout {
                id: receiptEditor
                width: parent ? parent.width : 0
                spacing: 10
                readonly property var printerNames: page.selfCheck.printers()
                Component.onCompleted: load()
                function load() {
                    const s = page.selfCheck.settings
                    printReceipts.checked = s.printReceipts
                    printer.currentIndex = Math.max(0, printerNames.indexOf(s.printer) + 1)
                    receiptLogo.checked = s.receiptLogo
                    emailReceipts.checked = s.emailReceipts
                    subject.text = s.emailSubject
                    header.text = s.receiptHeader
                    footer.text = s.receiptFooter
                }
                function save() {
                    page.save({printReceipts: printReceipts.checked,
                               printer: printer.currentIndex > 0 ? printerNames[printer.currentIndex - 1] : "",
                               receiptLogo: receiptLogo.checked,
                               emailReceipts: emailReceipts.checked, emailSubject: subject.text,
                               receiptHeader: header.text, receiptFooter: footer.text})
                }
                Caption {
                    Layout.fillWidth: true
                    text: qsTr("When patrons finish, they choose a printed or emailed receipt, or none. Receipts list what was checked out with its due date, and the last four characters of the card, never the patron's name.")
                }
                SettingsGroup {
                    title: qsTr("Printed")
                    CheckBox { id: printReceipts; objectName: "printReceipts"; text: qsTr("Offer printed receipts") }
                    RowLayout {
                        Layout.fillWidth: true
                        enabled: printReceipts.checked
                        Label { text: qsTr("Printer") }
                        ComboBox {
                            id: printer
                            Layout.fillWidth: true
                            model: [qsTr("The default printer")].concat(receiptEditor.printerNames)
                        }
                    }
                    CheckBox {
                        id: receiptLogo
                        objectName: "receiptLogo"
                        enabled: printReceipts.checked
                        text: qsTr("Print the logo at the top")
                    }
                    Caption {
                        Layout.fillWidth: true
                        text: page.selfCheck.logo.toString().length > 0
                              ? qsTr("The logo on the Kiosk page, in shades of grey. The receipt is only as long as its text: if your printer still feeds a whole page, choose its roll paper size (such as 80 × 3276 mm) in the printer's preferences.")
                              : qsTr("Choose a logo on the Kiosk page first. The receipt is only as long as its text: if your printer still feeds a whole page, choose its roll paper size (such as 80 × 3276 mm) in the printer's preferences.")
                    }
                }
                SettingsGroup {
                    title: qsTr("Emailed")
                    CheckBox { id: emailReceipts; objectName: "emailReceipts"; text: qsTr("Offer emailed receipts") }
                    Caption {
                        Layout.fillWidth: true
                        text: qsTr("They go to the email address Koha has for the patron, through the mail server on the Email page. Patrons without one are only offered a printed receipt.")
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        enabled: emailReceipts.checked
                        Label { text: qsTr("Subject") }
                        TextField { id: subject; Layout.fillWidth: true; Accessible.name: qsTr("Email subject") }
                    }
                }
                SettingsGroup {
                    title: qsTr("Text")
                    Label { text: qsTr("At the top (your library's name, address, phone)") }
                    TextArea { id: header; Layout.fillWidth: true; Layout.preferredHeight: 70; wrapMode: TextEdit.Wrap; Accessible.name: qsTr("Receipt header") }
                    Label { text: qsTr("At the bottom") }
                    TextArea { id: footer; Layout.fillWidth: true; Layout.preferredHeight: 52; wrapMode: TextEdit.Wrap; Accessible.name: qsTr("Receipt footer") }
                }
                StatusLine {}
                Buttons { saveName: "saveReceipts"; onSaveClicked: receiptEditor.save() }
            }
        }
    }

    // ---- Events and the screensaver -----------------------------------------
    readonly property Component eventsPage: Component {
        ScrollView {
            contentWidth: availableWidth
            clip: true
            ColumnLayout {
                id: eventsEditor
                width: parent ? parent.width : 0
                spacing: 10
                Component.onCompleted: load()
                function load() {
                    const s = page.selfCheck.settings
                    feed.text = s.eventsUrl
                    locations.text = s.eventsLocations
                    days.value = s.eventsDays
                    refresh.value = s.eventsRefresh
                    screensaver.value = s.screensaverMinutes
                    fromFolder.checked = s.slideSource === "folder"
                    fromEvents.checked = !fromFolder.checked
                    folder.text = s.slideFolder
                    slideSeconds.value = s.slideSeconds
                }
                function save() {
                    return page.save({eventsUrl: feed.text, eventsLocations: locations.text, eventsDays: days.value,
                                      eventsRefresh: refresh.value, screensaverMinutes: screensaver.value,
                                      slideSource: fromFolder.checked ? "folder" : "events", slideFolder: folder.text,
                                      slideSeconds: slideSeconds.value})
                }
                SettingsGroup {
                    title: qsTr("Events")
                    Caption {
                        Layout.fillWidth: true
                        text: qsTr("The welcome screen lists the library's upcoming events from its RSS feed, with their pictures; patrons tap one for the whole description. LibraryCalendar's feed (the calendar's address followed by /events/feed/rss) and ordinary RSS feeds both work.")
                    }
                    GridLayout {
                        columns: 2
                        columnSpacing: 12
                        rowSpacing: 8
                        Layout.fillWidth: true
                        Label { text: qsTr("Feed address") }
                        TextField { id: feed; objectName: "eventsUrl"; Layout.fillWidth: true; placeholderText: "https://calendar.example.org/events/feed/rss"; Accessible.name: qsTr("Events feed address") }
                        Label { text: qsTr("Only at") }
                        TextField { id: locations; objectName: "eventsLocations"; Layout.fillWidth: true; placeholderText: qsTr("Branch names, separated by commas (empty: all)"); Accessible.name: qsTr("Only events at these locations") }
                    }
                    RowLayout {
                        spacing: 8
                        Label { text: qsTr("Show the next") }
                        SpinBox { id: days; from: 1; to: 90; editable: true; Accessible.name: qsTr("Days of events") }
                        Label { text: qsTr("days, refreshed every") }
                        SpinBox { id: refresh; from: 10; to: 1440; stepSize: 10; editable: true; Accessible.name: qsTr("Refresh minutes") }
                        Label { text: qsTr("minutes") }
                    }
                    RowLayout {
                        spacing: 8
                        Button {
                            text: qsTr("Save and load now")
                            enabled: feed.text.length > 0
                            onClicked: { if (eventsEditor.save()) page.selfCheck.refreshEvents() }
                        }
                        Caption {
                            Layout.fillWidth: true
                            text: page.selfCheck.events.loading ? qsTr("Loading the feed…") : page.selfCheck.events.status
                        }
                    }
                }
                SettingsGroup {
                    title: qsTr("Screensaver")
                    RowLayout {
                        spacing: 8
                        Label { text: qsTr("Start after") }
                        SpinBox { id: screensaver; objectName: "screensaverMinutes"; from: 0; to: 240; editable: true; Accessible.name: qsTr("Screensaver minutes") }
                        Label { text: qsTr("minutes with nobody signed in (0: never)") }
                    }
                    RadioButton { id: fromEvents; text: qsTr("A slideshow of the upcoming events") }
                    RadioButton { id: fromFolder; objectName: "slidesFromFolder"; text: qsTr("A slideshow of the pictures in a folder") }
                    RowLayout {
                        Layout.fillWidth: true
                        Layout.leftMargin: 28
                        visible: fromFolder.checked
                        TextField { id: folder; Layout.fillWidth: true; readOnly: true; placeholderText: qsTr("Choose a folder…"); Accessible.name: qsTr("Pictures folder") }
                        Button { text: qsTr("Choose…"); onClicked: folderDialog.open() }
                    }
                    RowLayout {
                        spacing: 8
                        Label { text: qsTr("Each slide shows for") }
                        SpinBox { id: slideSeconds; from: 3; to: 120; editable: true; Accessible.name: qsTr("Seconds per slide") }
                        Label { text: qsTr("seconds") }
                    }
                    Caption { Layout.fillWidth: true; text: qsTr("Any touch or key ends the screensaver; scanning a library card signs in at once.") }
                }
                FolderDialog {
                    id: folderDialog
                    title: qsTr("Choose a folder of pictures")
                    onAccepted: folder.text = backend.urlToPath(selectedFolder)
                }
                StatusLine {}
                Buttons { saveName: "saveEvents"; onSaveClicked: eventsEditor.save() }
            }
        }
    }

    // ---- Reports ------------------------------------------------------------
    readonly property Component reportsPage: Component {
        ScrollView {
            contentWidth: availableWidth
            clip: true
            ColumnLayout {
                id: reportsEditor
                width: parent ? parent.width : 0
                spacing: 10
                Component.onCompleted: load()
                function load() {
                    const s = page.selfCheck.settings
                    reportEmail.checked = s.reportEmail
                    reportTo.text = s.reportTo
                    frequency.currentIndex = Math.max(0, frequency.indexOfValue(s.reportFrequency))
                    hour.currentIndex = s.reportHour
                }
                function save() {
                    page.save({reportEmail: reportEmail.checked, reportTo: reportTo.text,
                               reportFrequency: frequency.currentValue, reportHour: hour.currentIndex})
                }
                Caption {
                    Layout.fillWidth: true
                    text: qsTr("Every kiosk logs what it does: sign-ins, checkouts, renewals, refusals and receipts, by item but never by patron. Kiosk Stats shows the totals; this kiosk can also email them to staff.")
                }
                CheckBox { id: reportEmail; objectName: "reportEmail"; text: qsTr("Email reports") }
                GridLayout {
                    columns: 2
                    columnSpacing: 12
                    rowSpacing: 8
                    Layout.fillWidth: true
                    enabled: reportEmail.checked
                    Label { text: qsTr("To") }
                    TextField { id: reportTo; objectName: "reportTo"; Layout.fillWidth: true; placeholderText: qsTr("Addresses, separated by commas"); Accessible.name: qsTr("Report recipients") }
                    Label { text: qsTr("How often") }
                    ComboBox {
                        id: frequency
                        Layout.fillWidth: true
                        textRole: "text"
                        valueRole: "value"
                        model: [{value: "daily", text: qsTr("Daily: the day before, by hour")},
                                {value: "weekly", text: qsTr("Weekly: the week before, by day")},
                                {value: "monthly", text: qsTr("Monthly: the month before, by day")}]
                    }
                    Label { text: qsTr("At") }
                    ComboBox {
                        id: hour
                        Layout.fillWidth: true
                        model: Array.from({length: 24}, (_, h) => Qt.formatTime(new Date(2000, 0, 1, h, 0), Qt.locale().timeFormat(Locale.ShortFormat)))
                    }
                }
                Caption {
                    Layout.fillWidth: true
                    text: qsTr("Reports go through the mail server on the Email page, while STACKS is open. One missed while it was closed goes when it opens again.")
                }
                StatusLine {}
                Buttons { saveName: "saveReports"; onSaveClicked: reportsEditor.save() }
            }
        }
    }
}
