/* Gaze: steer the mouse with your eyes.
 *
 * The app owns the window, the theme, and the pointer. The heavy computer
 * vision runs in a separate Python worker so a failure in it cannot take the
 * window down with it.
 */
#include <QGuiApplication>
#include <QLocalSocket>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>

#include "backend.h"
#include "control.h"
#include "theme.h"

// Send a command to an instance that is already running. Returns false when
// there is none, so the caller can start one instead.
static bool sendCommandToRunningInstance(const QString &command) {
    QLocalSocket socket;
    socket.connectToServer(controlSocketName());
    if (!socket.waitForConnected(500))
        return false;
    socket.write(command.toUtf8() + "\n");
    socket.flush();
    socket.waitForBytesWritten(1000);
    socket.disconnectFromServer();
    return true;
}

int main(int argc, char *argv[]) {
    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("gaze"));
    app.setOrganizationName(QStringLiteral("gaze"));
    // Tells the compositor and the launcher which .desktop file and icon
    // belong to this window.
    app.setDesktopFileName(QStringLiteral("gaze"));
    app.setApplicationDisplayName(QStringLiteral("Gaze"));

    QQuickStyle::setStyle(QStringLiteral("Material"));

    // Command line options, so the app can be driven without the keyboard.
    bool calibrate = false;
    bool steer = false;
    bool startPaused = false;
    QString command;
    const QStringList arguments = app.arguments();
    for (int i = 1; i < arguments.size(); ++i) {
        const QString argument = arguments.at(i);
        if (argument == QStringLiteral("--calibrate"))
            calibrate = true;
        else if (argument == QStringLiteral("--steer"))
            steer = true;
        else if (argument == QStringLiteral("--paused"))
            startPaused = true;
        else if (argument == QStringLiteral("--command") && i + 1 < arguments.size())
            command = arguments.at(++i);
    }

    // A command aimed at an instance that is already running goes to it
    // rather than starting a second one.
    if (!command.isEmpty()) {
        if (sendCommandToRunningInstance(command))
            return 0;
        qInfo().noquote() << "gaze: no running instance to send" << command << "to";
        return 1;
    }

    Theme theme;
    Backend backend;
    backend.startControlServer();
    if (calibrate)
        backend.setStartWithCalibration();
    if (steer)
        backend.setStartWithSteering();
    if (startPaused)
        backend.setStartPaused();
    backend.applyStartupOptions();

    // Say why the app is going away, because a desktop app that quits on
    // its own is impossible to diagnose from the outside.
    QObject::connect(&app, &QGuiApplication::aboutToQuit, []() {
        qInfo() << "gaze: about to quit";
    });

    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
    engine.rootContext()->setContextProperty(QStringLiteral("backend"), &backend);
    engine.load(QUrl(QStringLiteral("qrc:/Main.qml")));

    if (engine.rootObjects().isEmpty())
        return 1;

    return app.exec();
}
