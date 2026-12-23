// STACKS desktop entry point.

#include <QApplication>
#include <QIcon>
#include <QKeyEvent>
#include <QKeySequence>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QStyleHints>
#include <QTimer>
#include <QUrl>
#include <QtWebEngineQuick/qtwebenginequickglobal.h>

#include "backend.h"
#include "kiosklock.h"
#include "releaseupdates.h"

int main(int argc, char *argv[]) {
    // Self Check Settings runs STACKS this way, as an administrator, to turn
    // the Windows key's shortcuts and Ctrl+Alt+Delete's options off or restore them for a
    // Windows user (see KioskLock). Nothing else starts.
    if (argc == 4 && qstrcmp(argv[1], KioskLock::HelperFlag) == 0)
        return KioskLock::windowsOptionsHelper(QString::fromLocal8Bit(argv[2]), QString::fromLocal8Bit(argv[3]));

    QtWebEngineQuick::initialize(); // before the app; no browser starts until one is shown
    QApplication app(argc, argv);
    app.setApplicationName("STACKS");
    app.setApplicationVersion(STACKS_VERSION);
    app.setDesktopFileName("stacks");
    app.setWindowIcon(QIcon(":/stacks.png"));
    // The app's own controls, drawn like Windows 11's (src/app/style), in the
    // colours of the chosen theme.
    QQuickStyle::setStyle("StacksStyle");
    // Hovered controls light up and module cards lift, as on Windows, even
    // where the desktop's Qt theme turns hover effects off (Omarchy's does).
    QGuiApplication::styleHints()->setUseHoverEffects(true);

    // --demo: use the simulated reader this session, whatever is saved.
    Backend backend({}, app.arguments().contains("--demo"));

    ReleaseUpdates updates;

    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("backend", &backend);
    engine.rootContext()->setContextProperty("updates", &updates);
    engine.load(QUrl("qrc:/Main.qml"));
    if (engine.rootObjects().isEmpty())
        return 1;
    // Check GitHub for a newer release, except while taking screenshots: the
    // pages look the same without it, and many runs in a row would use up
    // GitHub's 60 requests an hour.
    if (!qEnvironmentVariableIsSet("STACKS_SCREENSHOT"))
        QTimer::singleShot(0, &updates, &ReleaseUpdates::check);

    // Screenshots for the README and the Windows package check: with these
    // set, size the window to STACKS_SCREENSHOT_SIZE, press the keys in
    // STACKS_SCREENSHOT_KEYS through the window's Shortcuts (click:NAME clicks
    // a button by its objectName, type:TEXT and press:KEY type into the focused
    // control), save it once it
    // has settled, and quit.
    if (const QString shot = qEnvironmentVariable("STACKS_SCREENSHOT"); !shot.isEmpty()) {
        const QStringList size = qEnvironmentVariable("STACKS_SCREENSHOT_SIZE").split('x');
        if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst()); window && size.size() == 2)
            window->resize(size[0].toInt(), size[1].toInt());
        const QStringList keys = qEnvironmentVariable("STACKS_SCREENSHOT_KEYS").split(' ', Qt::SkipEmptyParts);
        for (int i = 0; i < keys.size(); ++i) {
            // type:TEXT types into the focused control; press:KEY presses one key there.
            if (keys[i].startsWith(u"type:") || keys[i].startsWith(u"press:")) {
                QTimer::singleShot(800 + i * 300, &app, [&engine, entry = keys[i]] {
                    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
                    if (!window)
                        return;
                    const auto send = [window](int key, const QString &text) {
                        QKeyEvent press(QEvent::KeyPress, key, Qt::NoModifier, text);
                        QKeyEvent release(QEvent::KeyRelease, key, Qt::NoModifier, text);
                        QCoreApplication::sendEvent(window, &press);
                        QCoreApplication::sendEvent(window, &release);
                    };
                    if (entry.startsWith(u"press:")) {
                        const QKeySequence key(entry.mid(6));
                        if (!key.isEmpty())
                            send(key[0].key(), {});
                        return;
                    }
                    for (const QChar c : entry.mid(5))
                        send(c.toUpper().unicode(), QString(c));
                });
                continue;
            }
            // click:NAME clicks the button with that objectName instead.
            if (keys[i].startsWith(u"click:")) {
                QTimer::singleShot(800 + i * 300, &app, [&engine, name = keys[i].mid(6)] {
                    QObject *root = engine.rootObjects().constFirst();
                    QList<QObject *> objects = root->findChildren<QObject *>();
                    // Items a Repeater makes are only in the visual tree, so walk
                    // that too (popups are in it, under the overlay).
                    if (auto *window = qobject_cast<QQuickWindow *>(root)) {
                        QList<QQuickItem *> items{window->contentItem()};
                        while (!items.isEmpty()) {
                            QQuickItem *item = items.takeFirst();
                            objects += item;
                            items += item->childItems();
                        }
                    }
                    for (QObject *object : objects) {
                        if (object->objectName() == name) {
                            QMetaObject::invokeMethod(object, "clicked");
                            break;
                        }
                    }
                });
                continue;
            }
            QTimer::singleShot(800 + i * 300, &app, [&engine, key = QKeySequence(keys[i])] {
                for (QObject *shortcut : engine.rootObjects().constFirst()->findChildren<QObject *>()) {
                    if (qstrcmp(shortcut->metaObject()->className(), "QQuickShortcut") == 0
                        && shortcut->property("enabled").toBool()
                        && QKeySequence(shortcut->property("sequence").toString()) == key) {
                        QMetaObject::invokeMethod(shortcut, "activated");
                        break;
                    }
                }
            });
        }
        const int delay = qEnvironmentVariableIsSet("STACKS_SCREENSHOT_DELAY_MS") ? qEnvironmentVariableIntValue("STACKS_SCREENSHOT_DELAY_MS") : 1500;
        QTimer::singleShot(800 + keys.size() * 300 + delay, &app, [&engine, shot] {
            if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst()))
                window->grabWindow().save(shot);
            QCoreApplication::quit();
        });
    }

    return app.exec();
}
