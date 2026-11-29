/* The app's state and work: it owns the gaze worker process, the calibration
 * flow, and the pointer. QML reads the properties and calls the actions. */
#pragma once

#include <QLocalServer>
#include <QLocalSocket>
#include <QObject>
#include <QPointF>
#include <QProcess>
#include <QString>
#include <QTimer>
#include <QVector>

#include "wayland-pointer.h"

class Backend : public QObject {
    Q_OBJECT

    Q_PROPERTY(bool faceVisible READ faceVisible NOTIFY gazeChanged)
    Q_PROPERTY(double confidence READ confidence NOTIFY gazeChanged)
    Q_PROPERTY(bool tooDark READ tooDark NOTIFY gazeChanged)
    Q_PROPERTY(double gazeX READ gazeX NOTIFY gazeChanged)
    Q_PROPERTY(double gazeY READ gazeY NOTIFY gazeChanged)
    Q_PROPERTY(bool steering READ steering NOTIFY steeringChanged)
    Q_PROPERTY(bool paused READ paused NOTIFY pausedChanged)
    Q_PROPERTY(bool calibrated READ calibrated NOTIFY calibrationChanged)
    Q_PROPERTY(bool calibrationSane READ calibrationSane NOTIFY calibrationChanged)
    Q_PROPERTY(double calibrationSpread READ calibrationSpread NOTIFY calibrationChanged)
    Q_PROPERTY(int calibrationCount READ calibrationCount NOTIFY calibrationChanged)
    Q_PROPERTY(int calibrationTotal READ calibrationTotal NOTIFY calibrationChanged)
    Q_PROPERTY(bool calibrating READ calibrating NOTIFY calibrationChanged)
    Q_PROPERTY(double targetX READ targetX NOTIFY calibrationChanged)
    Q_PROPERTY(int outputWidth READ outputWidth NOTIFY calibrationChanged)
    Q_PROPERTY(int outputHeight READ outputHeight NOTIFY calibrationChanged)
    Q_PROPERTY(int outputX READ outputX NOTIFY calibrationChanged)
    Q_PROPERTY(int outputY READ outputY NOTIFY calibrationChanged)
    Q_PROPERTY(double targetY READ targetY NOTIFY calibrationChanged)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    Q_PROPERTY(QString error READ error NOTIFY statusChanged)

public:
    explicit Backend(QObject *parent = nullptr);
    ~Backend() override;

    // Options given on the command line, so the app can be driven without
    // anyone touching the keyboard.
    void setStartWithCalibration() { startWithCalibration_ = true; }
    void setStartWithSteering() { startWithSteering_ = true; }
    void setStartPaused() { startPaused_ = true; }

    // Listen for commands from another copy of the app, so the running one
    // can be driven without either window holding the keyboard.
    void startControlServer();

    // Apply the options above. This has to happen after they are set, which
    // is after the constructor has run, so it cannot live in there.
    void applyStartupOptions();

    bool faceVisible() const { return faceVisible_; }
    double confidence() const { return confidence_; }
    bool tooDark() const { return tooDark_; }
    double gazeX() const { return gazeX_; }
    double gazeY() const { return gazeY_; }
    bool steering() const { return steering_; }
    bool paused() const { return paused_; }
    bool calibrated() const { return calibrated_; }
    bool calibrationSane() const { return calibrationSane_; }
    double calibrationSpread() const { return calibrationSpread_; }
    int calibrationCount() const { return calibrationCount_; }
    int calibrationTotal() const { return calibrationTotal_; }
    bool calibrating() const { return calibrating_; }
    double targetX() const { return targetX_; }
    double targetY() const { return targetY_; }
    int outputWidth() const { return outputWidth_; }
    int outputHeight() const { return outputHeight_; }
    int outputX() const { return outputX_; }
    int outputY() const { return outputY_; }
    QString status() const { return status_; }
    QString error() const { return error_; }

    // Actions exposed to QML.
    Q_INVOKABLE void startCalibration();
    Q_INVOKABLE void cancelCalibration();
    Q_INVOKABLE void toggleSteering();
    Q_INVOKABLE void togglePause();
    Q_INVOKABLE void resetCalibration();
    Q_INVOKABLE void applyCommand(const QString &command);

signals:
    void gazeChanged();
    void steeringChanged();
    void pausedChanged();
    void calibrationChanged();
    void statusChanged();

private:
    QString dataFile(const QString &name) const;
    void handleControlConnection();
    void applyCommandText(const QString &text);
    void startWorker();
    void readWorkerOutput();
    void sendCommand(const QString &json);
    void advanceCalibration();
    void showTarget(int index);
    void setStatus(const QString &status);
    void setError(const QString &error);
    void setPointerTarget(double x, double y);

    QProcess worker_;
    QTimer calibrationTimer_;
    WaylandPointer pointer_;

    bool faceVisible_ = false;
    double confidence_ = 0.0;
    bool tooDark_ = false;
    bool startWithCalibration_ = false;
    bool startWithSteering_ = false;
    bool startPaused_ = false;
    QLocalServer *controlServer_ = nullptr;
    double gazeX_ = 0.0;
    double gazeY_ = 0.0;
    bool steering_ = false;
    bool paused_ = false;
    // Steering is remembered across a pause, so resuming puts the user
    // back where they were.
    bool steeringBeforePause_ = false;
    bool calibrated_ = false;
    bool calibrationSane_ = true;
    double calibrationSpread_ = 0.0;
    int calibrationCount_ = 0;
    int calibrationTotal_ = 9;
    bool calibrating_ = false;
    int calibrationIndex_ = 0;
    double targetX_ = 0.5;
    double targetY_ = 0.5;
    QString status_;
    QString error_;

    // The output frame the pointer moves in, in logical pixels, and where
    // that output sits in the compositor's global layout.
    int outputWidth_ = 1280;
    int outputHeight_ = 800;
    int outputX_ = 0;
    int outputY_ = 0;

    // Where the calibration points sit, as fractions of the output.
    QVector<QPointF> calibrationPoints_;

    // Smoothed pointer position, so the cursor glides rather than jitters.
    double smoothX_ = -1.0;
    double smoothY_ = -1.0;
};
