// Koha's own login page, for signing in where the plain form can't: see
// kohabrowser.h. Loaded only while it's needed, since it starts a browser.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtWebEngine

Rectangle {
    id: browser
    property alias view: view
    color: backend.colors.surface
    border.color: backend.colors.grid
    radius: 6

    // In memory only, and gone with this view: no history, cookies or
    // passwords are kept.
    WebEngineProfile {
        id: browserProfile
        offTheRecord: true
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 1
        spacing: 0
        // Where this page really is, since a sign-in may lead elsewhere.
        RowLayout {
            Layout.fillWidth: true
            Layout.margins: 8
            spacing: 8
            Label {
                objectName: "browserAddress"
                Layout.fillWidth: true
                text: view.url.toString().split(/[?#]/)[0]
                textFormat: Text.PlainText
                elide: Text.ElideRight
                color: backend.colors.secondary
            }
            BusyIndicator {
                running: view.loading
                Layout.preferredWidth: 20
                Layout.preferredHeight: 20
            }
        }
        WebEngineView {
            id: view
            objectName: "kohaView"
            Layout.fillWidth: true
            Layout.fillHeight: true
            profile: browserProfile
            // Links that open a new window open here.
            onNewWindowRequested: request => view.url = request.requestedUrl
            onLoadingChanged: request => {
                if (request.status !== WebEngineView.LoadSucceededStatus)
                    return
                const page = view.url
                // Koha names the user on every page of its staff interface,
                // but not on its login pages.
                view.runJavaScript("(function() {"
                    + "if (document.getElementById('main_auth') || document.getElementById('loginform')) return null;"
                    + "var user = document.querySelector('.loggedinusername'), library = document.querySelector('.logged-in-branch-name');"
                    + "return user ? {user: user.textContent.trim(), library: library ? library.textContent.trim() : ''} : null;"
                    + "})()", who => {
                        if (who)
                            backend.kohaBrowser.arrived(page, who)
                    })
            }
        }
    }
    Component.onCompleted: {
        backend.kohaBrowser.watch(browserProfile)
        view.url = backend.koha.loginPage
        view.forceActiveFocus()
    }
}
