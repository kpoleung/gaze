/* The name of the local socket the app listens on for commands, and the
 * helper that sends one to a running instance.
 *
 * The window deliberately never takes the keyboard, so this is how the app
 * gets driven: from a keybinding, a script, or another copy of itself. */
#pragma once

#include <QDir>
#include <QString>
#include <QStandardPaths>

// The socket lives in the session's runtime directory, so it is private to
// the user and disappears when the session ends.
//
// It has to be an absolute path. QLocalServer would otherwise put it in the
// temporary directory, which differs between a terminal and a service, so
// the two would never find each other.
inline QString controlSocketName() {
    const QString runtime = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    return runtime + QStringLiteral("/gaze-control");
}
