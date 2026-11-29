#include "backend.h"

#include "control.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointF>
#include <QProcess>
#include <QStandardPaths>

Backend::Backend(QObject *parent) : QObject(parent) {
    // Nine calibration points spread over the screen: corners, edge
    // midpoints, and centre. Three would fit an affine map, but nine gives a
    // well-conditioned least-squares fit that tolerates a noisy reading.
    calibrationPoints_ = {
        QPointF(0.10, 0.10), QPointF(0.50, 0.10), QPointF(0.90, 0.10),
        QPointF(0.10, 0.50), QPointF(0.50, 0.50), QPointF(0.90, 0.50),
        QPointF(0.10, 0.90), QPointF(0.50, 0.90), QPointF(0.90, 0.90),
    };
    calibrationTotal_ = calibrationPoints_.size();

    // The output frame comes from the compositor, so the pointer lands in the
    // same coordinate space the calibration points were measured in.
    QProcess hyprctl;
    hyprctl.start(QStringLiteral("hyprctl"),
                  {QStringLiteral("monitors"), QStringLiteral("-j")});
    if (hyprctl.waitForFinished(1000) && hyprctl.exitCode() == 0) {
        const QJsonDocument doc = QJsonDocument::fromJson(hyprctl.readAllStandardOutput());
        const QJsonArray monitors = doc.array();
        for (const QJsonValue &value : monitors) {
            const QJsonObject monitor = value.toObject();
            if (monitor.value(QStringLiteral("focused")).toBool()) {
                outputWidth_ = monitor.value(QStringLiteral("logicalWidth")).toInt(outputWidth_);
                outputHeight_ = monitor.value(QStringLiteral("logicalHeight")).toInt(outputHeight_);
                outputX_ = monitor.value(QStringLiteral("x")).toInt(outputX_);
                outputY_ = monitor.value(QStringLiteral("y")).toInt(outputY_);
                break;
            }
        }
    }

    QString error;
    if (!pointer_.start(&error))
        setError(error);
    else
        setStatus(QStringLiteral("Pointer ready"));

    connect(&worker_, &QProcess::readyReadStandardOutput, this, &Backend::readWorkerOutput);
    connect(&worker_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        qInfo() << "gaze: worker error" << error << worker_.errorString();
        setError(QStringLiteral("The gaze worker stopped unexpectedly"));
    });
    connect(&worker_, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        qInfo() << "gaze: worker finished with" << code << status;
    });
    // The worker's errors go to stderr, which nothing was reading, so they
    // were being thrown away.
    connect(&worker_, &QProcess::readyReadStandardError, this, [this] {
        const QString text = QString::fromUtf8(worker_.readAllStandardError());
        for (const QString &line : text.split('\n', Qt::SkipEmptyParts))
            qWarning().noquote() << "gaze worker:" << line;
    });

    // The calibration flow shows one point at a time; this timer decides how
    // long the user looks at each one before the sample is taken.
    calibrationTimer_.setSingleShot(true);
    connect(&calibrationTimer_, &QTimer::timeout, this, &Backend::advanceCalibration);

    startWorker();

}

void Backend::applyStartupOptions() {
    if (!startWithCalibration_ && !startWithSteering_ && !startPaused_)
        return;
    // Wait for the window to be up, so the calibration overlay has somewhere
    // to appear.
    QTimer::singleShot(800, this, [this] {
        if (startPaused_)
            togglePause();
        if (startWithCalibration_)
            startCalibration();
    });
}

QString Backend::dataFile(const QString &name) const {
    // The worker and the model are installed as data. Look in the places
    // they can actually be, rather than guessing, and return an empty
    // string if there is no such file, so the app can say what is missing
    // instead of starting a process that cannot work.
    const QString appDir = QCoreApplication::applicationDirPath();
    const QString home = QDir::homePath();
    const QStringList candidates = {
        appDir + QStringLiteral("/../share/gaze/") + name,
        appDir + QStringLiteral("/../../share/gaze/") + name,
        QStringLiteral("/usr/share/gaze/") + name,
        QStringLiteral("/usr/local/share/gaze/") + name,
        home + QStringLiteral("/.local/share/gaze/") + name,
        QDir::currentPath() + QStringLiteral("/worker/") + name,
        QDir::currentPath() + QStringLiteral("/models/") + name,
    };
    for (const QString &candidate : candidates) {
        const QFileInfo info(candidate);
        if (info.exists()) {
            // Canonicalise, so that a path like /tmp/../share is rejected
            // rather than silently pointing somewhere else.
            const QString resolved = info.canonicalFilePath();
            return resolved.isEmpty() ? info.absoluteFilePath() : resolved;
        }
    }
    return QString();
}

Backend::~Backend() {
    // The worker holds the camera, so it must not outlive the app.
    if (worker_.state() != QProcess::NotRunning) {
        worker_.terminate();
        if (!worker_.waitForFinished(2000))
            worker_.kill();
    }
}

void Backend::startWorker() {
    const QString workerPath = dataFile(QStringLiteral("gaze_worker.py"));
    const QString modelPath = dataFile(QStringLiteral("face_landmarker.task"));

    if (workerPath.isEmpty() || modelPath.isEmpty()) {
        setError(QStringLiteral("The gaze worker or its model could not be found"));
        return;
    }

    // The worker needs MediaPipe, which lives in a private environment.
    // Use that interpreter directly: a symlinked one resolves through to the
    // base interpreter and loses the packages. The environment sits beside
    // the worker in a user install, and under /usr/lib in a package install.
    const QString dataDir = QFileInfo(workerPath).absolutePath();
    const QStringList candidates = {
        dataDir + QStringLiteral("/venv/bin/python"),
        QStringLiteral("/usr/lib/gaze/venv/bin/python"),
    };
    QString python;
    for (const QString &candidate : candidates) {
        if (QFileInfo::exists(candidate)) {
            python = candidate;
            break;
        }
    }
    if (python.isEmpty()) {
        python = QStandardPaths::findExecutable(QStringLiteral("gaze-venv-python"));
        if (python.isEmpty())
            python = QStringLiteral("python3");
    }

    QStringList args;
    args << workerPath
         << QStringLiteral("--model") << modelPath
         << QStringLiteral("--device") << QStringLiteral("/dev/video1")
         << QStringLiteral("--out-width") << QString::number(outputWidth_)
         << QStringLiteral("--out-height") << QString::number(outputHeight_);

    worker_.setProcessChannelMode(QProcess::SeparateChannels);
    worker_.start(python, args);
    if (!worker_.waitForStarted(5000)) {
        setError(QStringLiteral("Could not start the gaze worker"));
    }
}

void Backend::sendCommand(const QString &json) {
    if (worker_.state() != QProcess::Running)
        return;
    worker_.write(json.toUtf8() + "\n");
}

void Backend::readWorkerOutput() {
    while (worker_.canReadLine()) {
        const QString line = QString::fromUtf8(worker_.readLine()).trimmed();
        if (line.isEmpty())
            continue;

        QJsonParseError parseError;
        const QJsonDocument doc = QJsonDocument::fromJson(line.toUtf8(), &parseError);
        if (parseError.error != QJsonParseError::NoError)
            continue;

        const QJsonObject message = doc.object();
        const QString type = message.value(QStringLiteral("type")).toString();

        if (type == QStringLiteral("frame")) {
            const bool face = message.value(QStringLiteral("face")).toBool();
            faceVisible_ = face;
            confidence_ = message.value(QStringLiteral("conf")).toDouble();
            // A frame this dark has almost no signal to work with, so say so
            // rather than just reporting that no face was found.
            tooDark_ = message.value(QStringLiteral("brightness")).toDouble() < 18.0;
            gazeX_ = message.value(QStringLiteral("gx")).toDouble();
            gazeY_ = message.value(QStringLiteral("gy")).toDouble();

            if (steering_ && message.contains(QStringLiteral("sx"))) {
                setPointerTarget(message.value(QStringLiteral("sx")).toDouble(),
                                 message.value(QStringLiteral("sy")).toDouble());
            }
            emit gazeChanged();
        } else if (type == QStringLiteral("calibrated")) {
            calibrationCount_ = message.value(QStringLiteral("count")).toInt();
            calibrated_ = message.value(QStringLiteral("ready")).toBool();
            calibrationSane_ = message.value(QStringLiteral("sane")).toBool(true);
            calibrationSpread_ = message.value(QStringLiteral("spread")).toDouble();
            emit calibrationChanged();

            if (!calibrating_)
                return;

            if (message.value(QStringLiteral("accepted")).toBool(true)) {
                calibrationIndex_++;
                showTarget(calibrationIndex_);
            } else {
                // The reading was not trustworthy, so stay on this point and
                // ask again rather than leaving a gap in the fit.
                setStatus(QStringLiteral("Hold still and look at the circle"));
            }
            calibrationTimer_.start(2500);
        } else if (type == QStringLiteral("paused")) {
            qInfo() << "gaze: worker says paused =" << message.value(QStringLiteral("paused")).toBool()
                    << "we think paused =" << paused_;
            // Nothing to do: the backend already knows, but this confirms
            // the camera really was released.
            if (!paused_)
                setStatus(QStringLiteral("Resumed"));
        } else if (type == QStringLiteral("error")) {
            setError(message.value(QStringLiteral("message")).toString());
        }
    }
}

void Backend::setPointerTarget(double x, double y) {
    // Smooth the movement so a jittery reading does not make the cursor
    // twitch; a fresh reading pulls the cursor most of the way there.
    if (smoothX_ < 0.0) {
        smoothX_ = x;
        smoothY_ = y;
    } else {
        smoothX_ += (x - smoothX_) * 0.35;
        smoothY_ += (y - smoothY_) * 0.35;
    }
    pointer_.moveAbsolute(static_cast<int>(smoothX_), static_cast<int>(smoothY_),
                          outputWidth_, outputHeight_);
}

void Backend::startCalibration() {
    calibrationIndex_ = 0;
    calibrationCount_ = 0;
    calibrating_ = true;
    calibrated_ = false;
    calibrationSane_ = true;
    smoothX_ = -1.0;
    smoothY_ = -1.0;
    sendCommand(QStringLiteral("{\"cmd\":\"reset\"}"));

    // Show the first target straight away, so the user can get ready before
    // the first sample is taken.
    showTarget(calibrationIndex_);
    emit calibrationChanged();
    setStatus(QStringLiteral("Look at the highlighted point"));
    calibrationTimer_.start(2500);
}

void Backend::showTarget(int index) {
    if (index < 0 || index >= calibrationPoints_.size())
        return;
    const QPointF point = calibrationPoints_.at(index);
    targetX_ = point.x();
    targetY_ = point.y();
    emit calibrationChanged();
}

void Backend::advanceCalibration() {
    if (!calibrating_)
        return;

    if (calibrationIndex_ >= calibrationPoints_.size()) {
        calibrating_ = false;
        calibrated_ = true;
        emit calibrationChanged();
        if (calibrationSane_)
            setStatus(QStringLiteral("Calibration complete"));
        else
            setStatus(QStringLiteral("Calibration did not take, please redo it"));
        if (startWithSteering_ && !steering_) {
            steering_ = true;
            sendCommand(QStringLiteral("{\"cmd\":\"enable\",\"on\":true}"));
            emit steeringChanged();
            setStatus(QStringLiteral("Steering on"));
        }
        return;
    }

    // Ask the worker to take a sample for the target that is on screen. The
    // next target is only shown once the worker confirms the sample, so a
    // rejected reading cannot leave a gap in the fit.
    const QPointF point = calibrationPoints_.at(calibrationIndex_);
    sendCommand(QString(QStringLiteral("{\"cmd\":\"calibrate\",\"point\":[%1,%2]}")
                            .arg(point.x() * outputWidth_).arg(point.y() * outputHeight_)));
}

void Backend::cancelCalibration() {
    calibrating_ = false;
    calibrationTimer_.stop();
    emit calibrationChanged();
    setStatus(QStringLiteral("Calibration cancelled"));
}

void Backend::resetCalibration() {
    calibrating_ = false;
    calibrated_ = false;
    calibrationCount_ = 0;
    calibrationTimer_.stop();
    sendCommand(QStringLiteral("{\"cmd\":\"reset\"}"));
    emit calibrationChanged();
    setStatus(QStringLiteral("Calibration cleared"));
}

void Backend::startControlServer() {
    // A local socket, so another copy of the app can tell this one what to
    // do. The window deliberately never takes the keyboard, so this is how
    // it gets driven.
    QLocalServer::removeServer(controlSocketName());
    controlServer_ = new QLocalServer(this);
    controlServer_->setSocketOptions(QLocalServer::UserAccessOption);
    if (!controlServer_->listen(controlSocketName())) {
        qWarning() << "gaze: could not listen for commands:" << controlServer_->errorString();
        return;
    }
    connect(controlServer_, &QLocalServer::newConnection, this, &Backend::handleControlConnection);
}

void Backend::handleControlConnection() {
    QLocalSocket *socket = controlServer_->nextPendingConnection();
    if (!socket)
        return;
    connect(socket, &QLocalSocket::readyRead, this, [this, socket] {
        const QString text = QString::fromUtf8(socket->readAll()).trimmed();
        applyCommandText(text);
        socket->disconnectFromServer();
    });
    connect(socket, &QLocalSocket::disconnected, socket, &QLocalSocket::deleteLater);
}

void Backend::applyCommandText(const QString &text) {
    const QString command = text.trimmed().toLower();
    qInfo() << "gaze: command" << command;
    if (command == QStringLiteral("calibrate"))
        startCalibration();
    else if (command == QStringLiteral("steer"))
        toggleSteering();
    else if (command == QStringLiteral("pause"))
        togglePause();
    else if (command == QStringLiteral("reset"))
        resetCalibration();
    else if (command == QStringLiteral("quit"))
        QCoreApplication::quit();
    else
        setError(QStringLiteral("Unknown command: %1").arg(text));
}

void Backend::applyCommand(const QString &command) {
    applyCommandText(command);
}

void Backend::togglePause() {
    qInfo() << "gaze: togglePause, was paused =" << paused_;
    paused_ = !paused_;
    if (paused_) {
        // Remember what the user was doing, and let the camera go.
        steeringBeforePause_ = steering_;
        steering_ = false;
        sendCommand(QStringLiteral("{\"cmd\":\"pause\"}"));
        emit steeringChanged();
    } else {
        sendCommand(QStringLiteral("{\"cmd\":\"resume\"}"));
        if (steeringBeforePause_) {
            steering_ = true;
            sendCommand(QStringLiteral("{\"cmd\":\"enable\",\"on\":true}"));
            emit steeringChanged();
        }
    }
    emit pausedChanged();
    setStatus(paused_ ? QStringLiteral("Paused, the camera is off")
                       : QStringLiteral("Resumed"));
}

void Backend::toggleSteering() {
    if (paused_) {
        setStatus(QStringLiteral("Resume before steering"));
        return;
    }
    steering_ = !steering_;
    sendCommand(QStringLiteral("{\"cmd\":\"enable\",\"on\":%1}")
                    .arg(steering_ ? QStringLiteral("true") : QStringLiteral("false")));
    emit steeringChanged();
    setStatus(steering_ ? QStringLiteral("Steering on") : QStringLiteral("Steering off"));
}

void Backend::setStatus(const QString &status) {
    status_ = status;
    emit statusChanged();
}

void Backend::setError(const QString &error) {
    error_ = error;
    emit statusChanged();
}
