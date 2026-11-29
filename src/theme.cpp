#include "theme.h"

#include <QDir>
#include <QFile>
#include <QFileSystemWatcher>
#include <QProcess>
#include <QTextStream>

Theme::Theme(QObject *parent) : QObject(parent) {
    setThemeDirectory(QStringLiteral("%1/.local/state/omarchy/current/theme")
                          .arg(QDir::homePath()));
}

void Theme::setThemeDirectory(const QString &path) {
    directory_ = path;
    reload();
    watch();
}

void Theme::watch() {
    auto *watcher = new QFileSystemWatcher(this);
    const QString colors = directory_ + QStringLiteral("/colors.toml");
    if (QFile::exists(colors))
        watcher->addPath(colors);
    // The theme directory is a symlink that Omarchy repoints on a theme
    // switch, so watch the link itself as well as the file it points at.
    watcher->addPath(directory_);

    connect(watcher, &QFileSystemWatcher::fileChanged, this, [this](const QString &) {
        reload();
        watch();
    });
    connect(watcher, &QFileSystemWatcher::directoryChanged, this, [this](const QString &) {
        reload();
        watch();
    });
}

void Theme::reload() {
    QFile file(directory_ + QStringLiteral("/colors.toml"));
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return;

    QTextStream stream(&file);
    while (!stream.atEnd()) {
        const QString line = stream.readLine().trimmed();
        if (line.startsWith('#') || !line.contains('='))
            continue;
        const QString key = line.section('=', 0, 0).trimmed();
        QString value = line.section('=', 1).trimmed();
        value.remove('"');

        if (key == QStringLiteral("accent"))
            accent_ = value;
        else if (key == QStringLiteral("background") || key == QStringLiteral("dark_background"))
            background_ = value;
        else if (key == QStringLiteral("foreground"))
            foreground_ = value;
        else if (key == QStringLiteral("muted"))
            muted_ = value;
    }

    // Hyprland's rounding decides whether windows have square or rounded
    // corners, so the app must ask rather than assume.
    QProcess hyprctl;
    hyprctl.start(QStringLiteral("hyprctl"),
                  {QStringLiteral("getoption"), QStringLiteral("decoration:rounding")});
    if (hyprctl.waitForFinished(500) && hyprctl.exitCode() == 0) {
        const QString output = QString::fromUtf8(hyprctl.readAllStandardOutput());
        const int colon = output.indexOf(QLatin1Char(':'));
        if (colon >= 0) {
            bool ok = false;
            const int value = output.mid(colon + 1).trimmed().toInt(&ok);
            if (ok)
                radius_ = value;
        }
    }

    emit changed();
}
