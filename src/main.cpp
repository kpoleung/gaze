/* Gaze: steer the mouse with your eyes.
 *
 * The app owns the window, the theme, and the pointer. The heavy computer
 * vision runs in a separate Python worker so a failure in it cannot take the
 * window down with it.
 */
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>

#include "backend.h"
#include "theme.h"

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
    const QStringList arguments = app.arguments();
    for (int i = 1; i < arguments.size(); ++i) {
        if (arguments.at(i) == QStringLiteral("--calibrate"))
            calibrate = true;
        else if (arguments.at(i) == QStringLiteral("--steer"))
            steer = true;
        else if (arguments.at(i) == QStringLiteral("--paused"))
            startPaused = true;
    }

    Theme theme;
    Backend backend;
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
