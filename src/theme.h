/* Reads the live Omarchy theme so the app matches the rest of the desktop.
 *
 * Omarchy replaces the files in ~/.local/state/omarchy/current/theme on a
 * theme switch rather than editing them in place, so the watcher re-arms
 * itself every time it fires. */
#pragma once

#include <QObject>
#include <QString>

class Theme : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString accent READ accent NOTIFY changed)
    Q_PROPERTY(QString background READ background NOTIFY changed)
    Q_PROPERTY(QString foreground READ foreground NOTIFY changed)
    Q_PROPERTY(QString muted READ muted NOTIFY changed)
    Q_PROPERTY(int radius READ radius NOTIFY changed)

public:
    explicit Theme(QObject *parent = nullptr);

    QString accent() const { return accent_; }
    QString background() const { return background_; }
    QString foreground() const { return foreground_; }
    QString muted() const { return muted_; }
    int radius() const { return radius_; }

    // The theme directory is a parameter so tests can point it at a fixture.
    void setThemeDirectory(const QString &path);

    // Re-read the colours from disk. Public so a test can force a reload
    // instead of waiting for the file watcher.
    void reload();

signals:
    void changed();

private:
    void watch();

    QString directory_;
    QString accent_ = QStringLiteral("#e3924a");
    QString background_ = QStringLiteral("#151b22");
    QString foreground_ = QStringLiteral("#f4efe6");
    QString muted_ = QStringLiteral("#6e7c8a");
    int radius_ = 0;
};
