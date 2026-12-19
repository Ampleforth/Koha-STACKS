// Self Check's kiosk: the whole screen while Kiosk Mode runs. Patrons sign in
// with their card (scanned, or typed on the keypad) and PIN, check items out
// on the reader or with a barcode scanner, see their account and take a
// receipt. Idle, it lists the library's upcoming events, and after a while
// shows them (or a folder of pictures) as a full-screen slideshow.
//
// A barcode scanner types like a keyboard: everything typed goes to one
// hidden field, which gives it to whatever the screen is asking for. Only the
// staff exit keys, then the staff PIN, leave the kiosk.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: kiosk
    objectName: "kiosk"
    required property var app
    readonly property var sc: backend.selfCheck
    readonly property var colors: backend.colors
    readonly property var settings: sc.settings
    // Sizes follow the screen: 1 at 1600 × 900.
    readonly property real u: Math.max(0.6, Math.min(width / 1600, height / 900))
    readonly property color accent: colors.accent
    readonly property color good: colors.fields[2]
    readonly property color bad: colors.remove
    readonly property color caution: colors.fields[4]
    readonly property string libraryName: settings.libraryName || ""
    color: colors.background

    // Every click, tap, scroll and hover stops at the kiosk, whatever's
    // behind it; its own controls sit above this.
    MouseArea {
        anchors.fill: parent
        z: -1
        acceptedButtons: Qt.AllButtons
        hoverEnabled: true
        preventStealing: true
        onPressed: kiosk.sc.activity()
        onWheel: wheel => wheel.accepted = true
    }

    // Patrons see these, so no "item(s)": STACKS has no translations to
    // choose the form.
    function checkedOutText() {
        const n = kiosk.sc.checkedOut
        return n === 1 ? qsTr("You checked out 1 item.") : qsTr("You checked out %1 items.").arg(n)
    }

    // Text that reads on a colour.
    function onColor(c) {
        return 0.299 * c.r + 0.587 * c.g + 0.114 * c.b > 0.6 ? "#1b1b1b" : "#ffffff"
    }

    // ---- Typing: the scanner, a keyboard or the on-screen keypads -----------
    // Typing a card number on the welcome screen.
    property bool cardEntry: false
    readonly property string entry: scanInput.text
    function typeKey(text) {
        if (scanInput.text.length < 64)
            scanInput.text += text
        kiosk.sc.activity()
    }
    function backspaceKey() {
        scanInput.text = scanInput.text.slice(0, -1)
        kiosk.sc.activity()
    }
    // Enter, from the scanner, a keyboard or OK: whatever the screen asks for.
    function submit() {
        const text = scanInput.text.trim()
        scanInput.clear()
        if (text.length === 0)
            return
        const state = kiosk.sc.state
        if (state === "welcome" || state === "goodbye") {
            kiosk.cardEntry = false
            eventPopup.close()
            kiosk.sc.cardEntered(text)
        } else if (state === "pin") {
            kiosk.sc.pinEntered(text)
        } else if (state === "session") {
            kiosk.sc.itemEntered(text)
        }
    }
    function refocus() {
        if (!staffExit.opened && kiosk.visible && !scanInput.activeFocus)
            scanInput.forceActiveFocus()
    }
    TextInput {
        id: scanInput
        objectName: "kioskInput"
        width: 1
        height: 1
        opacity: 0
        focus: true
        maximumLength: 64
        onAccepted: kiosk.submit()
        Keys.onTabPressed: event => event.accepted = true
        Keys.onBacktabPressed: event => event.accepted = true
        Keys.onEscapePressed: event => {
            kiosk.cardEntry = false
            scanInput.clear()
            event.accepted = true
        }
    }
    Component.onCompleted: scanInput.forceActiveFocus()
    Connections {
        target: kiosk.Window.window
        function onActiveFocusItemChanged() { Qt.callLater(kiosk.refocus) }
    }
    Connections {
        target: kiosk.sc
        function onStateChanged() {
            scanInput.clear()
            kiosk.cardEntry = false
            eventPopup.close()
            sessionTabs.account = false
            saverTimer.restart()
        }
        function onActivitySeen() {
            kiosk.saving = false
            saverTimer.restart()
        }
        function onWarningChanged() {
            if (kiosk.sc.warning) {
                kiosk.warningLeft = kiosk.sc.warningSeconds
                warningTick.start()
            } else {
                warningTick.stop()
            }
        }
    }

    // The way out, for staff: the exit keys, then the staff PIN.
    Shortcut {
        sequence: kiosk.settings.exitKeys
        context: Qt.ApplicationShortcut
        onActivated: staffExit.prompt()
    }

    property date now: new Date()
    Timer { interval: 1000; running: true; repeat: true; onTriggered: kiosk.now = new Date() }

    // ---- Parts ----------------------------------------------------------------
    component KioskButton: AbstractButton {
        id: button
        property bool primary: false
        property real size: 26
        focusPolicy: Qt.NoFocus
        implicitHeight: 76 * kiosk.u
        implicitWidth: Math.max(180 * kiosk.u, buttonLabel.implicitWidth + 64 * kiosk.u)
        contentItem: Label {
            id: buttonLabel
            text: button.text
            font.pixelSize: button.size * kiosk.u
            font.weight: Font.DemiBold
            color: button.primary ? kiosk.onColor(kiosk.accent) : kiosk.colors.text
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
        }
        background: Rectangle {
            radius: 14 * kiosk.u
            opacity: button.enabled ? 1 : 0.45
            color: button.primary ? (button.down ? Qt.darker(kiosk.accent, 1.15) : kiosk.accent)
                                  : (button.down ? Qt.darker(kiosk.colors.surface, 1.08) : kiosk.colors.surface)
            border.width: button.primary ? 0 : Math.max(1, 2 * kiosk.u)
            border.color: kiosk.colors.grid
        }
    }
    component KeyButton: KioskButton {
        implicitWidth: 92 * kiosk.u
        implicitHeight: 76 * kiosk.u
        size: 30
        Layout.fillWidth: true
        Layout.preferredWidth: implicitWidth
    }
    // Digits, with letters a tap away (card numbers and Koha passwords can
    // have them).
    component Keypad: ColumnLayout {
        id: keypad
        property bool letters: false
        property bool shift: false
        property bool lettersAllowed: true
        signal typed(string text)
        signal erased()
        spacing: 10 * kiosk.u
        GridLayout {
            visible: !keypad.letters
            columns: 3
            columnSpacing: 10 * kiosk.u
            rowSpacing: 10 * kiosk.u
            Repeater {
                model: ["1", "2", "3", "4", "5", "6", "7", "8", "9"]
                delegate: KeyButton {
                    required property string modelData
                    objectName: "key" + modelData
                    text: modelData
                    onClicked: keypad.typed(modelData)
                }
            }
            KeyButton {
                text: keypad.lettersAllowed ? "ABC" : ""
                size: 22
                enabled: keypad.lettersAllowed
                opacity: keypad.lettersAllowed ? 1 : 0
                onClicked: keypad.letters = true
            }
            KeyButton { objectName: "key0"; text: "0"; onClicked: keypad.typed("0") }
            KeyButton { objectName: "keyBackspace"; text: "⌫"; onClicked: keypad.erased() }
        }
        Repeater {
            model: keypad.letters ? ["qwertyuiop", "asdfghjkl", "zxcvbnm"] : []
            delegate: RowLayout {
                required property string modelData
                required property int index
                spacing: 8 * kiosk.u
                Layout.alignment: Qt.AlignHCenter
                KeyButton {
                    visible: index === 2
                    text: "⇧"
                    implicitWidth: 76 * kiosk.u
                    primary: keypad.shift
                    onClicked: keypad.shift = !keypad.shift
                }
                Repeater {
                    model: modelData.split("")
                    delegate: KeyButton {
                        required property string modelData
                        implicitWidth: 64 * kiosk.u
                        text: keypad.shift ? modelData.toUpperCase() : modelData
                        size: 26
                        onClicked: keypad.typed(text)
                    }
                }
                KeyButton {
                    visible: index === 2
                    text: "⌫"
                    implicitWidth: 76 * kiosk.u
                    onClicked: keypad.erased()
                }
            }
        }
        RowLayout {
            visible: keypad.letters
            Layout.alignment: Qt.AlignHCenter
            spacing: 8 * kiosk.u
            KeyButton { text: "123"; size: 22; implicitWidth: 120 * kiosk.u; onClicked: { keypad.letters = false; keypad.shift = false } }
            KeyButton { text: qsTr("space"); size: 20; implicitWidth: 320 * kiosk.u; onClicked: keypad.typed(" ") }
        }
    }
    component Chip: Rectangle {
        property alias text: chipLabel.text
        property color tint: kiosk.accent
        implicitWidth: chipLabel.implicitWidth + 24 * kiosk.u
        implicitHeight: chipLabel.implicitHeight + 10 * kiosk.u
        radius: height / 2
        color: Qt.alpha(tint, 0.14)
        border.color: Qt.alpha(tint, 0.35)
        Label {
            id: chipLabel
            anchors.centerIn: parent
            font.pixelSize: 16 * kiosk.u
            font.weight: Font.Medium
            color: kiosk.colors.text
        }
    }
    component Card: Rectangle {
        radius: 20 * kiosk.u
        color: kiosk.colors.surface
        border.color: kiosk.colors.grid
        border.width: Math.max(1, kiosk.u)
    }
    component Notice: Rectangle {
        property alias text: noticeLabel.text
        property color tint: kiosk.bad
        Layout.fillWidth: true
        implicitHeight: noticeLabel.implicitHeight + 24 * kiosk.u
        radius: 12 * kiosk.u
        color: Qt.alpha(tint, 0.12)
        border.color: Qt.alpha(tint, 0.4)
        visible: text.length > 0
        Label {
            id: noticeLabel
            anchors.fill: parent
            anchors.margins: 12 * kiosk.u
            font.pixelSize: 21 * kiosk.u
            wrapMode: Text.Wrap
            verticalAlignment: Text.AlignVCenter
            color: kiosk.colors.text
        }
    }
    // A round mark: ✓ checked out, ✕ not, or busy.
    component StatusMark: Rectangle {
        property string status
        implicitWidth: 46 * kiosk.u
        implicitHeight: 46 * kiosk.u
        radius: width / 2
        color: status === "out" ? kiosk.good : status === "refused" ? kiosk.bad : Qt.alpha(kiosk.colors.secondary, 0.25)
        Label {
            anchors.centerIn: parent
            visible: parent.status !== "checking"
            text: parent.status === "out" ? "✓" : "✕"
            font.pixelSize: 26 * kiosk.u
            font.weight: Font.Bold
            color: "white"
        }
        BusyIndicator {
            anchors.centerIn: parent
            visible: parent.status === "checking"
            running: visible
            width: 40 * kiosk.u
            height: 40 * kiosk.u
        }
    }

    // The day an event is listed under: Today, Tomorrow, or its date.
    function dayLabel(iso) {
        if (!iso)
            return qsTr("Coming up")
        const day = new Date(iso + "T00:00:00")
        const today = new Date(kiosk.now.getFullYear(), kiosk.now.getMonth(), kiosk.now.getDate())
        const ahead = Math.round((day - today) / 86400000)
        if (ahead === 0)
            return qsTr("Today")
        if (ahead === 1)
            return qsTr("Tomorrow")
        return Qt.locale().toString(day, "dddd, MMMM d")
    }
    function placeText(event) {
        return [event.location, event.room].filter(part => part && part.length > 0).join(" · ")
    }
    // The events, a heading for each day.
    readonly property var eventDays: {
        const days = []
        let current = null
        for (const event of kiosk.sc.events.events) {
            if (!current || current.day !== event.day) {
                current = {day: event.day, events: []}
                days.push(current)
            }
            current.events.push(event)
        }
        return days
    }

    // ---- The bar along the top: the library, and the time -------------------
    Rectangle {
        id: topBar
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        height: 104 * kiosk.u
        color: kiosk.colors.surface
        Rectangle { anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom; height: Math.max(1, kiosk.u); color: kiosk.colors.grid }
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 36 * kiosk.u
            anchors.rightMargin: 36 * kiosk.u
            spacing: 22 * kiosk.u
            LogoImage {
                id: barLogo
                objectName: "kioskLogo"
                source: kiosk.sc.logo
                logoHeight: 68 * kiosk.u
                maxWidth: kiosk.width * 0.4
                Layout.preferredWidth: implicitWidth
                Layout.preferredHeight: implicitHeight
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 0
                Label {
                    objectName: "kioskLibraryName"
                    Layout.fillWidth: true
                    text: kiosk.libraryName || kiosk.settings.title
                    font.pixelSize: 32 * kiosk.u
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
                }
                Label {
                    Layout.fillWidth: true
                    visible: kiosk.libraryName.length > 0
                    text: kiosk.settings.title
                    font.pixelSize: 19 * kiosk.u
                    color: kiosk.colors.secondary
                    elide: Text.ElideRight
                }
            }
            ColumnLayout {
                spacing: 0
                Label {
                    Layout.alignment: Qt.AlignRight
                    text: Qt.formatTime(kiosk.now, Qt.locale().timeFormat(Locale.ShortFormat))
                    font.pixelSize: 32 * kiosk.u
                    font.weight: Font.DemiBold
                }
                Label {
                    Layout.alignment: Qt.AlignRight
                    text: Qt.locale().toString(kiosk.now, "dddd, MMMM d")
                    font.pixelSize: 18 * kiosk.u
                    color: kiosk.colors.secondary
                }
            }
        }
    }

    Item {
        id: stage
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: topBar.bottom
        anchors.bottom: parent.bottom
        anchors.margins: 32 * kiosk.u

        // ---- Welcome: sign in, and what's on --------------------------------
        RowLayout {
            anchors.fill: parent
            visible: kiosk.sc.state === "welcome"
            spacing: 28 * kiosk.u
            Card {
                Layout.fillHeight: true
                Layout.fillWidth: kiosk.eventDays.length === 0
                Layout.preferredWidth: kiosk.eventDays.length > 0 ? stage.width * 0.42 : -1
                ColumnLayout {
                    anchors.centerIn: parent
                    width: parent.width - 80 * kiosk.u
                    spacing: 22 * kiosk.u
                    // A library card, being scanned.
                    Item {
                        visible: !kiosk.cardEntry
                        Layout.alignment: Qt.AlignHCenter
                        implicitWidth: 260 * kiosk.u
                        implicitHeight: 164 * kiosk.u
                        Rectangle {
                            anchors.fill: parent
                            radius: 16 * kiosk.u
                            color: kiosk.accent
                            rotation: -6
                            Rectangle { x: 0; y: 34 * kiosk.u; width: parent.width; height: 26 * kiosk.u; color: Qt.alpha("black", 0.25) }
                            Row {
                                x: 26 * kiosk.u
                                y: 92 * kiosk.u
                                spacing: 5 * kiosk.u
                                Repeater {
                                    model: [3, 6, 2, 5, 3, 7, 2, 4, 6, 3, 2, 5, 4, 3]
                                    delegate: Rectangle {
                                        required property int modelData
                                        width: modelData * kiosk.u
                                        height: 46 * kiosk.u
                                        color: kiosk.onColor(kiosk.accent)
                                    }
                                }
                            }
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        text: kiosk.cardEntry ? qsTr("Type your card number") : kiosk.settings.title
                        font.pixelSize: 44 * kiosk.u
                        font.weight: Font.Bold
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                    }
                    Label {
                        Layout.fillWidth: true
                        visible: !kiosk.cardEntry
                        text: kiosk.settings.welcome
                        font.pixelSize: 26 * kiosk.u
                        color: kiosk.colors.secondary
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                    }
                    Notice { objectName: "kioskMessage"; text: kiosk.sc.message }
                    // Typing the card number instead.
                    Rectangle {
                        visible: kiosk.cardEntry
                        Layout.fillWidth: true
                        implicitHeight: 76 * kiosk.u
                        radius: 12 * kiosk.u
                        color: kiosk.colors.background
                        border.color: kiosk.accent
                        border.width: Math.max(1, 2 * kiosk.u)
                        Label {
                            anchors.centerIn: parent
                            text: kiosk.entry
                            font.pixelSize: 34 * kiosk.u
                            font.letterSpacing: 2 * kiosk.u
                        }
                    }
                    Keypad {
                        visible: kiosk.cardEntry
                        Layout.alignment: Qt.AlignHCenter
                        onTyped: text => kiosk.typeKey(text)
                        onErased: kiosk.backspaceKey()
                    }
                    RowLayout {
                        Layout.alignment: Qt.AlignHCenter
                        spacing: 14 * kiosk.u
                        KioskButton {
                            objectName: "typeCard"
                            visible: !kiosk.cardEntry
                            text: qsTr("Type my card number")
                            onClicked: { scanInput.clear(); kiosk.sc.clearMessage(); kiosk.cardEntry = true }
                        }
                        KioskButton {
                            visible: kiosk.cardEntry
                            text: qsTr("Cancel")
                            onClicked: { scanInput.clear(); kiosk.cardEntry = false }
                        }
                        KioskButton {
                            objectName: "cardOk"
                            visible: kiosk.cardEntry
                            primary: true
                            enabled: kiosk.entry.trim().length > 0
                            text: qsTr("Sign in")
                            onClicked: kiosk.submit()
                        }
                    }
                }
            }
            // Upcoming events, as the library's website lists them.
            Card {
                visible: kiosk.eventDays.length > 0
                Layout.fillWidth: true
                Layout.fillHeight: true
                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 28 * kiosk.u
                    spacing: 12 * kiosk.u
                    Label {
                        text: qsTr("Upcoming events")
                        font.pixelSize: 32 * kiosk.u
                        font.weight: Font.Bold
                    }
                    ListView {
                        id: eventList
                        objectName: "kioskEvents"
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        spacing: 6 * kiosk.u
                        model: kiosk.eventDays
                        boundsBehavior: Flickable.StopAtBounds
                        ScrollBar.vertical: ScrollBar { width: 10 * kiosk.u }
                        delegate: ColumnLayout {
                            id: dayBlock
                            required property var modelData
                            width: ListView.view.width - 16 * kiosk.u
                            spacing: 0
                            Label {
                                Layout.topMargin: 14 * kiosk.u
                                Layout.bottomMargin: 6 * kiosk.u
                                text: kiosk.dayLabel(dayBlock.modelData.day)
                                font.pixelSize: 24 * kiosk.u
                                font.weight: Font.DemiBold
                                color: kiosk.accent
                            }
                            Rectangle { Layout.fillWidth: true; height: Math.max(1, 2 * kiosk.u); color: Qt.alpha(kiosk.accent, 0.5) }
                            Repeater {
                                model: dayBlock.modelData.events
                                delegate: AbstractButton {
                                    id: eventRow
                                    required property var modelData
                                    objectName: "event"
                                    Layout.fillWidth: true
                                    focusPolicy: Qt.NoFocus
                                    implicitHeight: rowContent.implicitHeight + 28 * kiosk.u
                                    onClicked: { kiosk.sc.activity(); eventPopup.show(eventRow.modelData) }
                                    background: Rectangle {
                                        color: eventRow.down ? Qt.alpha(kiosk.accent, 0.08) : "transparent"
                                        Rectangle { anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom; height: Math.max(1, kiosk.u); color: kiosk.colors.grid }
                                    }
                                    contentItem: RowLayout {
                                        id: rowContent
                                        spacing: 20 * kiosk.u
                                        Rectangle {
                                            Layout.alignment: Qt.AlignTop
                                            Layout.topMargin: 14 * kiosk.u
                                            Layout.preferredWidth: 168 * kiosk.u
                                            Layout.preferredHeight: 118 * kiosk.u
                                            radius: 8 * kiosk.u
                                            color: Qt.alpha(kiosk.accent, 0.1)
                                            clip: true
                                            Image {
                                                id: thumb
                                                anchors.fill: parent
                                                source: eventRow.modelData.image
                                                fillMode: Image.PreserveAspectCrop
                                                asynchronous: true
                                                sourceSize.width: 336 * kiosk.u
                                                visible: status === Image.Ready
                                            }
                                            // No picture: the day of the month.
                                            Label {
                                                anchors.centerIn: parent
                                                visible: thumb.status !== Image.Ready
                                                text: eventRow.modelData.start ? new Date(eventRow.modelData.start).getDate() : "★"
                                                font.pixelSize: 44 * kiosk.u
                                                font.weight: Font.Bold
                                                color: kiosk.accent
                                            }
                                        }
                                        ColumnLayout {
                                            Layout.fillWidth: true
                                            Layout.topMargin: 12 * kiosk.u
                                            spacing: 4 * kiosk.u
                                            Label {
                                                text: eventRow.modelData.timeText
                                                visible: text.length > 0
                                                font.pixelSize: 18 * kiosk.u
                                                font.weight: Font.Medium
                                                color: kiosk.colors.secondary
                                            }
                                            Label {
                                                Layout.fillWidth: true
                                                text: eventRow.modelData.title
                                                font.pixelSize: 24 * kiosk.u
                                                font.weight: Font.DemiBold
                                                color: kiosk.accent
                                                wrapMode: Text.Wrap
                                                maximumLineCount: 2
                                                elide: Text.ElideRight
                                            }
                                            Label {
                                                Layout.fillWidth: true
                                                text: kiosk.placeText(eventRow.modelData)
                                                visible: text.length > 0
                                                font.pixelSize: 18 * kiosk.u
                                                elide: Text.ElideRight
                                            }
                                            Label {
                                                Layout.fillWidth: true
                                                text: eventRow.modelData.summary
                                                visible: text.length > 0
                                                font.pixelSize: 18 * kiosk.u
                                                color: kiosk.colors.secondary
                                                wrapMode: Text.Wrap
                                                maximumLineCount: 3
                                                elide: Text.ElideRight
                                            }
                                            Flow {
                                                Layout.fillWidth: true
                                                visible: eventRow.modelData.ages.length > 0
                                                spacing: 8 * kiosk.u
                                                Repeater {
                                                    model: eventRow.modelData.ages
                                                    delegate: Chip { required property string modelData; text: modelData }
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
        }

        // ---- PIN ---------------------------------------------------------------
        Card {
            anchors.centerIn: parent
            visible: kiosk.sc.state === "pin"
            width: Math.min(parent.width, 760 * kiosk.u)
            height: Math.min(parent.height, pinContent.implicitHeight + 72 * kiosk.u)
            ColumnLayout {
                id: pinContent
                anchors.centerIn: parent
                width: parent.width - 80 * kiosk.u
                spacing: 20 * kiosk.u
                Label {
                    Layout.fillWidth: true
                    text: qsTr("Enter your PIN")
                    font.pixelSize: 40 * kiosk.u
                    font.weight: Font.Bold
                    horizontalAlignment: Text.AlignHCenter
                }
                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: 76 * kiosk.u
                    radius: 12 * kiosk.u
                    color: kiosk.colors.background
                    border.color: kiosk.accent
                    border.width: Math.max(1, 2 * kiosk.u)
                    Label {
                        objectName: "pinDots"
                        anchors.centerIn: parent
                        text: "●".repeat(kiosk.entry.length)
                        font.pixelSize: 30 * kiosk.u
                        font.letterSpacing: 8 * kiosk.u
                    }
                }
                Notice { text: kiosk.sc.message }
                Keypad {
                    Layout.alignment: Qt.AlignHCenter
                    onTyped: text => kiosk.typeKey(text)
                    onErased: kiosk.backspaceKey()
                }
                RowLayout {
                    Layout.alignment: Qt.AlignHCenter
                    spacing: 14 * kiosk.u
                    KioskButton { objectName: "pinCancel"; text: qsTr("Cancel"); onClicked: kiosk.sc.cancel() }
                    KioskButton {
                        objectName: "pinOk"
                        primary: true
                        enabled: kiosk.entry.length > 0
                        text: qsTr("Sign in")
                        onClicked: kiosk.submit()
                    }
                }
            }
        }

        // ---- Signing in ----------------------------------------------------------
        ColumnLayout {
            anchors.centerIn: parent
            visible: kiosk.sc.state === "signingIn"
            spacing: 24 * kiosk.u
            BusyIndicator { Layout.alignment: Qt.AlignHCenter; running: parent.visible; implicitWidth: 96 * kiosk.u; implicitHeight: 96 * kiosk.u }
            Label { text: qsTr("Signing you in…"); font.pixelSize: 34 * kiosk.u; Layout.alignment: Qt.AlignHCenter }
        }

        // ---- Signed in: check out, or see the account ------------------------
        ColumnLayout {
            anchors.fill: parent
            visible: kiosk.sc.state === "session"
            spacing: 20 * kiosk.u
            RowLayout {
                Layout.fillWidth: true
                spacing: 20 * kiosk.u
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 10 * kiosk.u
                    Label {
                        objectName: "patronGreeting"
                        Layout.fillWidth: true
                        text: kiosk.sc.patron.name ? qsTr("Hello, %1").arg(kiosk.sc.patron.name) : qsTr("Hello")
                        font.pixelSize: 40 * kiosk.u
                        font.weight: Font.Bold
                        elide: Text.ElideRight
                    }
                    Flow {
                        Layout.fillWidth: true
                        spacing: 10 * kiosk.u
                        Chip {
                            visible: (kiosk.sc.patron.holdsReady || 0) > 0
                            tint: kiosk.good
                            text: (kiosk.sc.patron.holdsReady || 0) === 1 ? qsTr("1 hold ready to pick up")
                                  : qsTr("%1 holds ready to pick up").arg(kiosk.sc.patron.holdsReady || 0)
                        }
                        Chip {
                            visible: (kiosk.sc.patron.overdue || 0) > 0
                            tint: kiosk.bad
                            text: qsTr("%n overdue", "", kiosk.sc.patron.overdue || 0)
                        }
                        Chip {
                            visible: (kiosk.sc.patron.fines || "").length > 0
                            tint: kiosk.caution
                            text: qsTr("Owed: %1").arg(kiosk.sc.patron.fines || "")
                        }
                    }
                }
                KioskButton {
                    objectName: "kioskDone"
                    primary: true
                    size: 30
                    implicitWidth: 260 * kiosk.u
                    implicitHeight: 90 * kiosk.u
                    enabled: !kiosk.sc.busy
                    text: qsTr("I'm done")
                    onClicked: kiosk.sc.finish()
                }
            }
            Notice { text: kiosk.sc.patron.screenMessage || ""; tint: kiosk.caution }
            Notice {
                visible: kiosk.sc.patron.canCheckout === false
                text: qsTr("Your card can't check items out right now. Please see staff.")
            }
            // Check out | My account
            RowLayout {
                id: sessionTabs
                property bool account: false
                spacing: 12 * kiosk.u
                KioskButton {
                    objectName: "tabCheckout"
                    primary: !sessionTabs.account
                    text: kiosk.sc.checkedOut > 0 ? qsTr("Check out (%1)").arg(kiosk.sc.checkedOut) : qsTr("Check out")
                    onClicked: sessionTabs.account = false
                }
                KioskButton {
                    objectName: "tabAccount"
                    primary: sessionTabs.account
                    text: qsTr("My account")
                    onClicked: {
                        sessionTabs.account = true
                        kiosk.sc.loadAccount()
                    }
                }
            }
            // Checking out
            RowLayout {
                visible: !sessionTabs.account
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 24 * kiosk.u
                Card {
                    Layout.preferredWidth: stage.width * 0.34
                    Layout.fillHeight: true
                    ColumnLayout {
                        anchors.centerIn: parent
                        width: parent.width - 64 * kiosk.u
                        spacing: 18 * kiosk.u
                        // A book on the pad.
                        Item {
                            Layout.alignment: Qt.AlignHCenter
                            implicitWidth: 240 * kiosk.u
                            implicitHeight: 150 * kiosk.u
                            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 40 * kiosk.u; radius: 10 * kiosk.u; color: Qt.alpha(kiosk.accent, 0.35) }
                            Rectangle {
                                x: 60 * kiosk.u
                                y: 0
                                width: 120 * kiosk.u
                                height: 120 * kiosk.u
                                radius: 6 * kiosk.u
                                color: kiosk.colors.purple || "#7a46b8"
                                rotation: -8
                                Rectangle { x: 26 * kiosk.u; y: 30 * kiosk.u; width: 70 * kiosk.u; height: 14 * kiosk.u; radius: 4 * kiosk.u; color: "#fffdf8" }
                            }
                        }
                        Label {
                            Layout.fillWidth: true
                            text: qsTr("Place your items on the pad")
                            font.pixelSize: 30 * kiosk.u
                            font.weight: Font.DemiBold
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.Wrap
                        }
                        Label {
                            Layout.fillWidth: true
                            text: qsTr("A few at a time is fine. You can also scan each item's barcode.")
                            font.pixelSize: 21 * kiosk.u
                            color: kiosk.colors.secondary
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.Wrap
                        }
                        Notice {
                            tint: kiosk.caution
                            text: backend.readerState === "ready" ? ""
                                  : backend.readerState === "searching" ? qsTr("Connecting to the pad… Meanwhile, scan each item's barcode.")
                                  : qsTr("The pad isn't working right now: please scan each item's barcode.")
                        }
                        Notice { text: kiosk.sc.message }
                    }
                }
                Item {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Label {
                        anchors.centerIn: parent
                        visible: itemList.count === 0
                        text: qsTr("Your items will appear here.")
                        font.pixelSize: 26 * kiosk.u
                        color: kiosk.colors.secondary
                    }
                ListView {
                    id: itemList
                    objectName: "kioskItems"
                    anchors.fill: parent
                    clip: true
                    spacing: 12 * kiosk.u
                    model: kiosk.sc.items
                    ScrollBar.vertical: ScrollBar { width: 10 * kiosk.u }
                    delegate: Card {
                        id: itemCard
                        required property var modelData
                        width: ListView.view.width - 16 * kiosk.u
                        implicitHeight: itemContent.implicitHeight + 32 * kiosk.u
                        radius: 14 * kiosk.u
                        RowLayout {
                            id: itemContent
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.margins: 20 * kiosk.u
                            spacing: 18 * kiosk.u
                            StatusMark { status: itemCard.modelData.status }
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 4 * kiosk.u
                                Label {
                                    Layout.fillWidth: true
                                    text: itemCard.modelData.title || itemCard.modelData.itemId
                                    font.pixelSize: 24 * kiosk.u
                                    font.weight: Font.DemiBold
                                    wrapMode: Text.Wrap
                                    maximumLineCount: 2
                                    elide: Text.ElideRight
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: itemCard.modelData.status === "checking" ? qsTr("Checking out…")
                                          : itemCard.modelData.status === "out" ? (itemCard.modelData.due ? qsTr("Due %1").arg(itemCard.modelData.due) : qsTr("Checked out"))
                                          : itemCard.modelData.message
                                    font.pixelSize: 20 * kiosk.u
                                    color: itemCard.modelData.status === "refused" ? kiosk.bad
                                           : itemCard.modelData.status === "out" ? kiosk.colors.text : kiosk.colors.secondary
                                    wrapMode: Text.Wrap
                                }
                                Label {
                                    Layout.fillWidth: true
                                    visible: itemCard.modelData.security === "failed"
                                    text: itemCard.modelData.message
                                    font.pixelSize: 20 * kiosk.u
                                    color: kiosk.caution
                                    wrapMode: Text.Wrap
                                }
                            }
                        }
                    }
                }
                }
            }
            // The account
            Card {
                visible: sessionTabs.account
                Layout.fillWidth: true
                Layout.fillHeight: true
                readonly property var account: kiosk.sc.account
                Flickable {
                    id: accountFlick
                    anchors.fill: parent
                    anchors.margins: 28 * kiosk.u
                    contentHeight: accountContent.implicitHeight
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    ScrollBar.vertical: ScrollBar { width: 10 * kiosk.u }
                    ColumnLayout {
                        id: accountContent
                        width: accountFlick.width - 20 * kiosk.u
                        spacing: 12 * kiosk.u
                        readonly property var account: kiosk.sc.account
                        RowLayout {
                            visible: accountContent.account.loading === true
                            spacing: 14 * kiosk.u
                            BusyIndicator { running: parent.visible; implicitWidth: 48 * kiosk.u; implicitHeight: 48 * kiosk.u }
                            Label { text: qsTr("Loading your account…"); font.pixelSize: 22 * kiosk.u }
                        }
                        Notice { text: accountContent.account.error || "" }
                        Label {
                            text: qsTr("On loan (%1)").arg((accountContent.account.loans || []).length)
                            font.pixelSize: 28 * kiosk.u
                            font.weight: Font.Bold
                        }
                        Label {
                            visible: (accountContent.account.loans || []).length === 0 && accountContent.account.loading === false
                            text: qsTr("Nothing on loan.")
                            font.pixelSize: 21 * kiosk.u
                            color: kiosk.colors.secondary
                        }
                        Repeater {
                            model: accountContent.account.loans || []
                            delegate: Rectangle {
                                id: loanRow
                                required property var modelData
                                Layout.fillWidth: true
                                implicitHeight: loanContent.implicitHeight + 24 * kiosk.u
                                radius: 12 * kiosk.u
                                color: kiosk.colors.background
                                RowLayout {
                                    id: loanContent
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.verticalCenter: parent.verticalCenter
                                    anchors.margins: 16 * kiosk.u
                                    spacing: 16 * kiosk.u
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 2 * kiosk.u
                                        Label {
                                            Layout.fillWidth: true
                                            text: loanRow.modelData.title
                                            font.pixelSize: 22 * kiosk.u
                                            font.weight: Font.DemiBold
                                            elide: Text.ElideRight
                                        }
                                        Label {
                                            Layout.fillWidth: true
                                            text: loanRow.modelData.overdue ? qsTr("Overdue: was due %1").arg(loanRow.modelData.due)
                                                                            : qsTr("Due %1").arg(loanRow.modelData.due)
                                            visible: loanRow.modelData.due.length > 0
                                            font.pixelSize: 19 * kiosk.u
                                            color: loanRow.modelData.overdue ? kiosk.bad : kiosk.colors.secondary
                                        }
                                        Label {
                                            Layout.fillWidth: true
                                            visible: loanRow.modelData.renewMessage.length > 0
                                            text: loanRow.modelData.renewMessage
                                            font.pixelSize: 19 * kiosk.u
                                            color: loanRow.modelData.renewed ? kiosk.good : kiosk.bad
                                            wrapMode: Text.Wrap
                                        }
                                    }
                                    BusyIndicator {
                                        visible: loanRow.modelData.renewing
                                        running: visible
                                        implicitWidth: 44 * kiosk.u
                                        implicitHeight: 44 * kiosk.u
                                    }
                                    KioskButton {
                                        objectName: "renew"
                                        visible: !loanRow.modelData.renewing && !loanRow.modelData.renewed
                                        implicitHeight: 62 * kiosk.u
                                        size: 22
                                        text: qsTr("Renew")
                                        onClicked: kiosk.sc.renew(loanRow.modelData.itemId)
                                    }
                                }
                            }
                        }
                        Label {
                            Layout.topMargin: 16 * kiosk.u
                            text: qsTr("Holds ready to pick up (%1)").arg((accountContent.account.holds || []).length)
                            font.pixelSize: 28 * kiosk.u
                            font.weight: Font.Bold
                        }
                        Label {
                            visible: (accountContent.account.holds || []).length === 0 && accountContent.account.loading === false
                            text: qsTr("None waiting.")
                            font.pixelSize: 21 * kiosk.u
                            color: kiosk.colors.secondary
                        }
                        Repeater {
                            model: accountContent.account.holds || []
                            delegate: Label {
                                required property var modelData
                                Layout.fillWidth: true
                                text: "•  " + modelData.title
                                font.pixelSize: 22 * kiosk.u
                                wrapMode: Text.Wrap
                            }
                        }
                        Label {
                            Layout.topMargin: 16 * kiosk.u
                            text: (kiosk.sc.patron.fines || "").length > 0 ? qsTr("Fines and fees: %1").arg(kiosk.sc.patron.fines)
                                                                            : qsTr("Fines and fees")
                            font.pixelSize: 28 * kiosk.u
                            font.weight: Font.Bold
                        }
                        Label {
                            visible: (accountContent.account.fines || []).length === 0 && (kiosk.sc.patron.fines || "").length === 0
                                     && accountContent.account.loading === false
                            text: qsTr("Nothing owed.")
                            font.pixelSize: 21 * kiosk.u
                            color: kiosk.colors.secondary
                        }
                        Repeater {
                            model: accountContent.account.fines || []
                            delegate: Label {
                                required property var modelData
                                Layout.fillWidth: true
                                text: "•  " + modelData.text
                                font.pixelSize: 21 * kiosk.u
                                wrapMode: Text.Wrap
                            }
                        }
                    }
                }
            }
        }

        // ---- A receipt? ------------------------------------------------------------
        Card {
            anchors.centerIn: parent
            visible: kiosk.sc.state === "receipt"
            width: Math.min(parent.width, 820 * kiosk.u)
            height: receiptContent.implicitHeight + 96 * kiosk.u
            ColumnLayout {
                id: receiptContent
                anchors.centerIn: parent
                width: parent.width - 96 * kiosk.u
                spacing: 22 * kiosk.u
                Label {
                    Layout.fillWidth: true
                    text: qsTr("Would you like a receipt?")
                    font.pixelSize: 40 * kiosk.u
                    font.weight: Font.Bold
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                }
                Label {
                    Layout.fillWidth: true
                    text: kiosk.checkedOutText()
                    font.pixelSize: 24 * kiosk.u
                    color: kiosk.colors.secondary
                    horizontalAlignment: Text.AlignHCenter
                }
                KioskButton {
                    objectName: "receiptPrint"
                    Layout.fillWidth: true
                    visible: kiosk.settings.printReceipts
                    primary: true
                    text: qsTr("Print a receipt")
                    onClicked: kiosk.sc.receipt("print")
                }
                KioskButton {
                    objectName: "receiptEmail"
                    Layout.fillWidth: true
                    visible: kiosk.settings.emailReceipts && (kiosk.sc.patron.email || "").length > 0
                    primary: !kiosk.settings.printReceipts
                    text: qsTr("Email it to %1").arg(kiosk.sc.patron.email || "")
                    onClicked: kiosk.sc.receipt("email")
                }
                KioskButton {
                    objectName: "receiptNone"
                    Layout.fillWidth: true
                    text: qsTr("No receipt")
                    onClicked: kiosk.sc.receipt("none")
                }
            }
        }

        // ---- Goodbye -----------------------------------------------------------------
        ColumnLayout {
            anchors.centerIn: parent
            width: Math.min(parent.width, 900 * kiosk.u)
            visible: kiosk.sc.state === "goodbye"
            spacing: 22 * kiosk.u
            Rectangle {
                Layout.alignment: Qt.AlignHCenter
                implicitWidth: 140 * kiosk.u
                implicitHeight: 140 * kiosk.u
                radius: width / 2
                color: kiosk.good
                Label { anchors.centerIn: parent; text: "✓"; color: "white"; font.pixelSize: 80 * kiosk.u; font.weight: Font.Bold }
            }
            Label {
                objectName: "goodbye"
                Layout.fillWidth: true
                text: kiosk.sc.patron.name ? qsTr("Thank you, %1!").arg(kiosk.sc.patron.name) : qsTr("Thank you!")
                font.pixelSize: 44 * kiosk.u
                font.weight: Font.Bold
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
            }
            Label {
                Layout.fillWidth: true
                visible: kiosk.sc.checkedOut > 0
                text: kiosk.checkedOutText()
                font.pixelSize: 26 * kiosk.u
                horizontalAlignment: Text.AlignHCenter
            }
            Label {
                Layout.fillWidth: true
                text: kiosk.sc.message
                visible: text.length > 0
                font.pixelSize: 24 * kiosk.u
                color: kiosk.colors.secondary
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
            }
            Label {
                Layout.fillWidth: true
                text: qsTr("Remember to take your card and your items.")
                font.pixelSize: 24 * kiosk.u
                color: kiosk.colors.secondary
                horizontalAlignment: Text.AlignHCenter
            }
        }
    }

    // ---- Still there? -----------------------------------------------------------
    property int warningLeft: 0
    Timer { id: warningTick; interval: 1000; repeat: true; onTriggered: kiosk.warningLeft = Math.max(0, kiosk.warningLeft - 1) }
    Rectangle {
        anchors.fill: parent
        visible: kiosk.sc.warning
        z: 40
        color: Qt.rgba(0, 0, 0, 0.55)
        MouseArea { anchors.fill: parent; onPressed: kiosk.sc.activity() }
        Card {
            anchors.centerIn: parent
            width: Math.min(parent.width - 64 * kiosk.u, 760 * kiosk.u)
            height: warningContent.implicitHeight + 80 * kiosk.u
            ColumnLayout {
                id: warningContent
                anchors.centerIn: parent
                width: parent.width - 80 * kiosk.u
                spacing: 20 * kiosk.u
                Label {
                    Layout.fillWidth: true
                    text: qsTr("Are you still there?")
                    font.pixelSize: 40 * kiosk.u
                    font.weight: Font.Bold
                    horizontalAlignment: Text.AlignHCenter
                }
                Label {
                    Layout.fillWidth: true
                    text: kiosk.warningLeft === 1 ? qsTr("You'll be signed out in 1 second.")
                                             : qsTr("You'll be signed out in %1 seconds.").arg(kiosk.warningLeft)
                    font.pixelSize: 24 * kiosk.u
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                }
                KioskButton {
                    objectName: "stillHere"
                    Layout.alignment: Qt.AlignHCenter
                    primary: true
                    text: qsTr("I'm still here")
                    onClicked: kiosk.sc.activity()
                }
            }
        }
    }

    // ---- An event, in full ----------------------------------------------------------
    Popup {
        id: eventPopup
        objectName: "eventPopup"
        property var event: ({})
        function show(event) {
            eventPopup.event = event
            open()
        }
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(kiosk.width - 96 * kiosk.u, 1000 * kiosk.u)
        height: Math.min(kiosk.height - 96 * kiosk.u, eventContent.implicitHeight + 150 * kiosk.u)
        modal: true
        focus: false
        padding: 0
        closePolicy: Popup.CloseOnPressOutside
        onClosed: kiosk.refocus()
        background: Rectangle { radius: 20 * kiosk.u; color: kiosk.colors.surface }
        contentItem: ColumnLayout {
            spacing: 0
            Flickable {
                id: eventFlick
                Layout.fillWidth: true
                Layout.fillHeight: true
                contentHeight: eventContent.implicitHeight
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar { width: 10 * kiosk.u }
                ColumnLayout {
                    id: eventContent
                    width: eventFlick.width
                    spacing: 14 * kiosk.u
                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 380 * kiosk.u
                        visible: popupImage.status === Image.Ready
                        color: Qt.darker(kiosk.colors.surface, 1.5)
                        radius: 20 * kiosk.u
                        clip: true
                        Image {
                            id: popupImage
                            anchors.fill: parent
                            source: eventPopup.event.image || ""
                            fillMode: Image.PreserveAspectFit
                            asynchronous: true
                        }
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.margins: 36 * kiosk.u
                        spacing: 12 * kiosk.u
                        Label {
                            Layout.fillWidth: true
                            text: eventPopup.event.title || ""
                            font.pixelSize: 36 * kiosk.u
                            font.weight: Font.Bold
                            wrapMode: Text.Wrap
                        }
                        Label {
                            Layout.fillWidth: true
                            text: [kiosk.dayLabel(eventPopup.event.day), eventPopup.event.timeText].filter(part => part && part.length > 0).join(" · ")
                            font.pixelSize: 22 * kiosk.u
                            font.weight: Font.DemiBold
                            color: kiosk.accent
                            wrapMode: Text.Wrap
                        }
                        Label {
                            Layout.fillWidth: true
                            text: eventPopup.event.location ? kiosk.placeText(eventPopup.event) : ""
                            visible: text.length > 0
                            font.pixelSize: 21 * kiosk.u
                            wrapMode: Text.Wrap
                        }
                        Flow {
                            Layout.fillWidth: true
                            spacing: 8 * kiosk.u
                            Repeater {
                                model: eventPopup.event.ages || []
                                delegate: Chip { required property string modelData; text: modelData }
                            }
                        }
                        Label {
                            objectName: "eventBody"
                            Layout.fillWidth: true
                            Layout.topMargin: 8 * kiosk.u
                            text: eventPopup.event.body || eventPopup.event.summary || ""
                            textFormat: Text.RichText
                            font.pixelSize: 21 * kiosk.u
                            wrapMode: Text.Wrap
                            lineHeight: 1.15
                        }
                    }
                }
            }
            KioskButton {
                objectName: "eventClose"
                Layout.alignment: Qt.AlignRight
                Layout.margins: 20 * kiosk.u
                text: qsTr("Close")
                onClicked: eventPopup.close()
            }
        }
    }

    // ---- Staff: the PIN that leaves the kiosk -----------------------------------
    Popup {
        id: staffExit
        objectName: "staffExit"
        property int failures: 0
        property bool locked: false
        function prompt() {
            pinField.clear()
            wrong.visible = false
            open()
        }
        function tryPin() {
            if (locked || pinField.text.length === 0)
                return
            if (kiosk.sc.checkStaffPin(pinField.text)) {
                pinField.clear()
                failures = 0
                close()
                backend.openPage("home")
                return
            }
            pinField.clear()
            wrong.visible = true
            // A few tries, then a pause, so it can't be guessed at the kiosk.
            if (++failures >= 5) {
                locked = true
                lockout.start()
            }
        }
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(kiosk.width - 64 * kiosk.u, 560 * kiosk.u)
        modal: true
        focus: true
        closePolicy: Popup.NoAutoClose
        padding: 36 * kiosk.u
        onOpened: { pinField.forceActiveFocus(); idleClose.restart() }
        onClosed: { pinField.clear(); idleClose.stop(); kiosk.refocus() }
        Timer { id: lockout; interval: 60000; onTriggered: { staffExit.locked = false; staffExit.failures = 0 } }
        // Left open, it closes by itself.
        Timer { id: idleClose; interval: 30000; onTriggered: staffExit.close() }
        background: Rectangle { radius: 20 * kiosk.u; color: kiosk.colors.surface; border.color: kiosk.colors.grid }
        contentItem: ColumnLayout {
            spacing: 18 * kiosk.u
            Label {
                Layout.fillWidth: true
                text: qsTr("Staff PIN")
                font.pixelSize: 34 * kiosk.u
                font.weight: Font.Bold
                horizontalAlignment: Text.AlignHCenter
            }
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 72 * kiosk.u
                radius: 12 * kiosk.u
                color: kiosk.colors.background
                border.color: kiosk.accent
                border.width: Math.max(1, 2 * kiosk.u)
                TextInput {
                    id: pinField
                    objectName: "staffPinField"
                    anchors.fill: parent
                    anchors.margins: 12 * kiosk.u
                    echoMode: TextInput.Password
                    passwordCharacter: "●"
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    font.pixelSize: 30 * kiosk.u
                    color: kiosk.colors.text
                    maximumLength: 12
                    validator: RegularExpressionValidator { regularExpression: /[0-9]*/ }
                    onTextChanged: idleClose.restart()
                    onAccepted: staffExit.tryPin()
                    Keys.onEscapePressed: event => { staffExit.close(); event.accepted = true }
                }
            }
            Label {
                id: wrong
                Layout.fillWidth: true
                visible: false
                text: staffExit.locked ? qsTr("Too many tries. Wait a minute, then try again.") : qsTr("That isn't the staff PIN.")
                color: kiosk.bad
                font.pixelSize: 20 * kiosk.u
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
            }
            Keypad {
                Layout.alignment: Qt.AlignHCenter
                lettersAllowed: false
                onTyped: text => { if (pinField.text.length < 12) pinField.text += text }
                onErased: pinField.text = pinField.text.slice(0, -1)
            }
            RowLayout {
                Layout.alignment: Qt.AlignHCenter
                spacing: 14 * kiosk.u
                KioskButton { text: qsTr("Cancel"); onClicked: staffExit.close() }
                KioskButton {
                    objectName: "staffExitOk"
                    primary: true
                    enabled: !staffExit.locked && pinField.text.length > 0
                    text: qsTr("Exit kiosk")
                    onClicked: staffExit.tryPin()
                }
            }
        }
    }

    // ---- The screensaver: a slideshow --------------------------------------------
    property bool saving: false
    Timer {
        id: saverTimer
        interval: Math.max(1, kiosk.settings.screensaverMinutes) * 60000
        running: kiosk.settings.screensaverMinutes > 0 && kiosk.sc.state === "welcome" && !kiosk.saving
                 && !kiosk.cardEntry && !staffExit.opened
        onTriggered: {
            eventPopup.close()
            kiosk.saving = true
        }
    }
    // The pictures in the folder, or the events (with their pictures or
    // without), or the library's welcome when there's neither.
    readonly property var slides: {
        if (kiosk.settings.slideSource === "folder" && kiosk.sc.slideImages.length > 0)
            return kiosk.sc.slideImages.map(url => ({kind: "picture", image: url}))
        const events = kiosk.sc.events.events
        if (events.length > 0)
            return events.slice(0, 30).map(event => ({kind: "event", event: event}))
        return [{kind: "welcome"}]
    }
    onSavingChanged: {
        if (saving)
            saver.begin()
    }

    Item {
        id: saver
        objectName: "screensaver"
        anchors.fill: parent
        z: 60
        visible: kiosk.saving
        property int index: 0
        property bool aFront: true
        property real progress: 1
        property string effect: "fade"
        readonly property var effects: ["fade", "slide", "push", "zoom", "wipe", "drift"]
        function begin() {
            index = 0
            aFront = true
            layerA.slide = kiosk.slides[0]
            progress = 1
        }
        function next() {
            if (kiosk.slides.length < 2)
                return
            index = (index + 1) % kiosk.slides.length
            const incoming = aFront ? layerB : layerA
            incoming.slide = kiosk.slides[index]
            // A different transition each time.
            const others = effects.filter(name => name !== effect)
            effect = others[Math.floor(Math.random() * others.length)]
            aFront = !aFront
            progress = 0
            transition.restart()
        }
        NumberAnimation { id: transition; target: saver; property: "progress"; from: 0; to: 1; duration: 1200; easing.type: Easing.InOutCubic }
        Timer {
            interval: kiosk.settings.slideSeconds * 1000
            repeat: true
            running: saver.visible && kiosk.slides.length > 1
            onTriggered: saver.next()
        }
        Rectangle { anchors.fill: parent; color: "black" }
        Slide { id: layerA; front: saver.aFront }
        Slide { id: layerB; front: !saver.aFront }
        // Along the bottom: how to begin, and the time.
        Rectangle {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: 96 * kiosk.u
            z: 5
            gradient: Gradient {
                GradientStop { position: 0; color: Qt.rgba(0, 0, 0, 0) }
                GradientStop { position: 1; color: Qt.rgba(0, 0, 0, 0.7) }
            }
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 36 * kiosk.u
                anchors.rightMargin: 36 * kiosk.u
                spacing: 18 * kiosk.u
                Label {
                    Layout.fillWidth: true
                    text: qsTr("Touch the screen or scan your library card to begin")
                    font.pixelSize: 24 * kiosk.u
                    font.weight: Font.DemiBold
                    color: "white"
                    elide: Text.ElideRight
                }
                Label {
                    text: Qt.formatTime(kiosk.now, Qt.locale().timeFormat(Locale.ShortFormat))
                    font.pixelSize: 28 * kiosk.u
                    font.weight: Font.DemiBold
                    color: "white"
                }
            }
        }
        MouseArea { anchors.fill: parent; z: 10; onPressed: { kiosk.saving = false; kiosk.sc.activity() } }
    }

    // The slide a slide's content shows, from its Loader. The Loader's slide
    // and the content it loads both follow the layer's slide, in either
    // order, so content can briefly have none.
    function slideOf(content) {
        const loader = content ? content.parent : null
        return loader && loader.slide ? loader.slide : ({})
    }

    // One slide, coming in (front) or going out, as the transition says.
    component Slide: Item {
        id: layer
        property var slide: null
        property bool front: false
        readonly property real p: saver.progress
        readonly property string fx: saver.effect
        width: saver.width
        height: saver.height
        z: front ? 2 : 1
        visible: slide !== null && (front || p < 1)
        opacity: front && (fx === "fade" || fx === "zoom" || fx === "drift") ? p : 1
        x: front ? (fx === "slide" ? (1 - p) * width : fx === "drift" ? (1 - p) * 90 * kiosk.u : 0)
                 : (fx === "slide" ? -p * width * 0.3 : 0)
        y: front ? (fx === "push" ? (1 - p) * height : 0) : (fx === "push" ? -p * height : 0)
        scale: front ? (fx === "zoom" ? 1.12 - 0.12 * p : 1) : (fx === "zoom" ? 1 + 0.06 * p : 1)
        // Slowly closer while it shows.
        property real drift: 1
        NumberAnimation on drift {
            running: layer.front && saver.visible
            from: 1
            to: 1.07
            duration: kiosk.settings.slideSeconds * 1000 + 1500
        }
        // The wipe uncovers the new slide from the left.
        Item {
            width: layer.front && layer.fx === "wipe" ? layer.p * layer.width : layer.width
            height: layer.height
            clip: true
            Loader {
                width: layer.width
                height: layer.height
                sourceComponent: !layer.slide ? null
                                 : layer.slide.kind === "picture" ? pictureSlide
                                 : layer.slide.kind === "event" ? eventSlide : welcomeSlide
                property var slide: layer.slide
                property real drift: layer.drift
            }
        }
    }
    Component {
        id: pictureSlide
        Rectangle {
            color: "black"
            Image {
                anchors.fill: parent
                source: kiosk.slideOf(parent).image || ""
                fillMode: Image.PreserveAspectFit
                asynchronous: true
                scale: parent.parent ? parent.parent.drift : 1
                sourceSize.width: kiosk.width
            }
        }
    }
    Component {
        id: eventSlide
        Rectangle {
            id: slideRoot
            readonly property var event: kiosk.slideOf(slideRoot).event || ({})
            readonly property bool pictured: slideImage.status === Image.Ready
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: Qt.darker(kiosk.accent, 2.6) }
                GradientStop { position: 1; color: Qt.darker(kiosk.accent, 1.5) }
            }
            Item {
                id: pictureSide
                anchors.left: parent.left
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                anchors.margins: 64 * kiosk.u
                anchors.bottomMargin: 120 * kiosk.u
                width: slideRoot.pictured ? parent.width * 0.5 : 0
                clip: true
                Image {
                    id: slideImage
                    anchors.fill: parent
                    source: slideRoot.event.image || ""
                    fillMode: Image.PreserveAspectFit
                    asynchronous: true
                    scale: slideRoot.parent ? slideRoot.parent.drift : 1
                }
            }
            ColumnLayout {
                anchors.left: pictureSide.right
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                anchors.verticalCenterOffset: -30 * kiosk.u
                anchors.leftMargin: slideRoot.pictured ? 56 * kiosk.u : 120 * kiosk.u
                anchors.rightMargin: 96 * kiosk.u
                spacing: 18 * kiosk.u
                Label {
                    text: qsTr("COMING UP")
                    font.pixelSize: 22 * kiosk.u
                    font.weight: Font.Bold
                    font.letterSpacing: 4 * kiosk.u
                    color: Qt.lighter(kiosk.accent, 1.6)
                }
                Label {
                    Layout.fillWidth: true
                    text: slideRoot.event.title || ""
                    font.pixelSize: (slideRoot.pictured ? 54 : 72) * kiosk.u
                    font.weight: Font.Bold
                    color: "white"
                    wrapMode: Text.Wrap
                    maximumLineCount: 4
                    elide: Text.ElideRight
                }
                Label {
                    Layout.fillWidth: true
                    text: [kiosk.dayLabel(slideRoot.event.day || ""), slideRoot.event.timeText].filter(part => part && part.length > 0).join(" · ")
                    font.pixelSize: 30 * kiosk.u
                    font.weight: Font.DemiBold
                    color: "white"
                    wrapMode: Text.Wrap
                }
                Label {
                    Layout.fillWidth: true
                    text: kiosk.placeText(slideRoot.event)
                    visible: text.length > 0
                    font.pixelSize: 26 * kiosk.u
                    color: Qt.rgba(1, 1, 1, 0.85)
                    wrapMode: Text.Wrap
                }
                Label {
                    Layout.fillWidth: true
                    Layout.topMargin: 8 * kiosk.u
                    text: slideRoot.event.summary || ""
                    visible: text.length > 0
                    font.pixelSize: 24 * kiosk.u
                    color: Qt.rgba(1, 1, 1, 0.8)
                    wrapMode: Text.Wrap
                    maximumLineCount: 5
                    elide: Text.ElideRight
                }
            }
            LogoImage {
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 40 * kiosk.u
                width: implicitWidth
                height: implicitHeight
                source: kiosk.sc.logo
                logoHeight: 56 * kiosk.u
                maxWidth: parent.width * 0.3
            }
        }
    }
    Component {
        id: welcomeSlide
        Rectangle {
            gradient: Gradient {
                GradientStop { position: 0; color: Qt.darker(kiosk.accent, 2.4) }
                GradientStop { position: 1; color: Qt.darker(kiosk.accent, 1.4) }
            }
            ColumnLayout {
                anchors.centerIn: parent
                width: parent.width * 0.8
                spacing: 28 * kiosk.u
                scale: parent.parent ? parent.parent.drift : 1
                LogoImage {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.preferredWidth: implicitWidth
                    Layout.preferredHeight: implicitHeight
                    source: kiosk.sc.logo
                    logoHeight: 120 * kiosk.u
                    maxWidth: kiosk.width * 0.6
                }
                Label {
                    Layout.fillWidth: true
                    text: kiosk.libraryName || kiosk.settings.title
                    font.pixelSize: 72 * kiosk.u
                    font.weight: Font.Bold
                    color: "white"
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                }
                Label {
                    Layout.fillWidth: true
                    text: kiosk.settings.welcome
                    font.pixelSize: 34 * kiosk.u
                    color: Qt.rgba(1, 1, 1, 0.85)
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                }
            }
        }
    }
}
