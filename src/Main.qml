import QtQuick
import QtQuick.Controls.Material
import QtQuick.Layouts

ApplicationWindow {
    id: root

    width: 720
    height: 520
    visible: true
    title: qsTr("Gaze")
    color: theme.background
    Material.theme: Material.Dark
    Material.accent: theme.accent
    Material.roundedScale: theme.radius

    // The window must never take the keyboard. It is a status panel that
    // sits over the desktop, and if it held the focus it would swallow the
    // keystrokes meant for whatever the user is actually working in.
    flags: Qt.Tool | Qt.WindowDoesNotAcceptFocus

    Shortcut {
        sequence: "Ctrl+Q"
        onActivated: Qt.quit()
    }
    Shortcut {
        sequence: "C"
        onActivated: backend.startCalibration()
    }
    Shortcut {
        sequence: "Space"
        onActivated: backend.toggleSteering()
    }
    Shortcut {
        sequence: "Escape"
        onActivated: backend.cancelCalibration()
    }
    Shortcut {
        sequence: "P"
        onActivated: backend.togglePause()
    }
    Shortcut {
        sequence: "?"
        onActivated: helpOverlay.open()
    }

    header: ToolBar {
        background: Rectangle {
            color: theme.background
        }
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 16
            anchors.rightMargin: 16

            Label {
                text: qsTr("Gaze")
                font.pixelSize: 18
                font.bold: true
                color: theme.foreground
            }

            Item { Layout.fillWidth: true }

            Rectangle {
                visible: backend.steering
                radius: Math.min(4, theme.radius)
                implicitWidth: steeringLabel.implicitWidth + 20
                implicitHeight: 26
                color: theme.accent
                Label {
                    id: steeringLabel
                    anchors.centerIn: parent
                    text: qsTr("Steering")
                    font.pixelSize: 12
                    font.bold: true
                    color: theme.background
                }
            }

            Rectangle {
                visible: backend.paused
                radius: Math.min(4, theme.radius)
                implicitWidth: pausedLabel.implicitWidth + 20
                implicitHeight: 26
                color: theme.muted
                Label {
                    id: pausedLabel
                    anchors.centerIn: parent
                    text: qsTr("Paused")
                    font.pixelSize: 12
                    font.bold: true
                    color: theme.background
                }
            }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 20
        spacing: 16

        // A live view of where the pointer is being steered, so the user can
        // see the mapping working (or see it drifting).
        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 260
            radius: theme.radius
            color: theme.background
            border.color: theme.accent
            border.width: 1

            // The output frame, drawn to scale.
            Rectangle {
                id: frame
                anchors.fill: parent
                anchors.margins: 12
                radius: Math.min(4, theme.radius)
                color: "transparent"
                border.color: theme.muted
                border.width: 1

                // Where the gaze is currently pointing.
                Rectangle {
                    id: gazeDot
                    width: 18
                    height: 18
                    radius: 9
                    color: theme.accent
                    visible: backend.faceVisible
                    x: frame.width * (backend.gazeX * 2.0 + 0.5) - width / 2
                    y: frame.height * (backend.gazeY * 1.2 + 0.5) - height / 2
                    Behavior on x { NumberAnimation { duration: 90 } }
                    Behavior on y { NumberAnimation { duration: 90 } }
                }
            }

            Label {
                anchors.centerIn: parent
                visible: backend.paused || !backend.faceVisible
                text: backend.paused
                      ? qsTr("Paused — press P to start again")
                      : (backend.tooDark
                         ? qsTr("The room is too dark to see you")
                         : qsTr("No face in view"))
                color: theme.muted
                font.pixelSize: 14
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 10

            Rectangle {
                width: 12
                height: 12
                radius: 6
                color: backend.faceVisible ? theme.accent : theme.muted
            }

            Label {
                text: backend.paused
                      ? qsTr("Paused — the camera is off")
                      : (backend.faceVisible
                         ? qsTr("Face tracked — confidence %1%").arg(Math.round(backend.confidence * 100))
                         : (backend.tooDark
                            ? qsTr("The room is too dark to see you")
                            : qsTr("Looking for a face")))
                color: theme.foreground
                font.pixelSize: 13
            }

            Item { Layout.fillWidth: true }

            // The raw gaze numbers, so the direction can be checked by
            // reading them rather than by judging where the pointer went.
            Label {
                visible: backend.faceVisible
                text: qsTr("gaze %1, %2").arg(backend.gazeX.toFixed(3)).arg(backend.gazeY.toFixed(3))
                color: theme.muted
                font.pixelSize: 12
                font.family: "JetBrainsMono Nerd Font"
            }

            Label {
                text: backend.status
                color: theme.muted
                font.pixelSize: 13
            }
        }

        // Progress through the calibration points.
        RowLayout {
            Layout.fillWidth: true
            spacing: 6
            visible: backend.calibrating || backend.calibrationCount > 0

            Repeater {
                model: backend.calibrationTotal
                delegate: Rectangle {
                    required property int index
                    Layout.fillWidth: true
                    height: 4
                    radius: Math.min(4, theme.radius)
                    color: index < backend.calibrationCount ? theme.accent : theme.muted
                    opacity: index < backend.calibrationCount ? 1.0 : 0.4
                }
            }
        }

        Label {
            Layout.fillWidth: true
            visible: backend.calibrated && !backend.calibrationSane
            text: qsTr("The calibration came out backwards, so the pointer would follow the wrong way. Press C to do it again, and watch each circle as it appears.")
            color: "#e0a24a"
            font.pixelSize: 13
            wrapMode: Text.WordWrap
        }

        Label {
            Layout.fillWidth: true
            visible: backend.calibrated && backend.calibrationSpread < 0.04
            text: qsTr("Your eyes did not move far enough across the screen for the calibration to mean much. Press C and follow each circle with your eyes this time.")
            color: "#e0a24a"
            font.pixelSize: 13
            wrapMode: Text.WordWrap
        }

        Label {
            Layout.fillWidth: true
            visible: backend.error.length > 0
            text: backend.error
            color: "#e06c6c"
            font.pixelSize: 13
            wrapMode: Text.WordWrap
        }

        Label {
            Layout.fillWidth: true
            text: qsTr("C calibrate  ·  Space steer  ·  P pause  ·  ? shortcuts  ·  Ctrl+Q quit")
            color: theme.muted
            font.pixelSize: 12
        }
    }

    // The full-screen calibration overlay, shown while calibrating. It has
    // to cover the whole output, because the target points are spread across
    // the screen and the user must look at each one where it appears.
    Window {
        id: calibrationWindow
        visible: backend.calibrating
        color: "transparent"
        flags: Qt.Tool | Qt.FramelessHint | Qt.WindowStaysOnTopHint
        title: qsTr("Gaze calibration")

        // Sized and placed to cover exactly the output the pointer lives in,
        // so the calibration targets land where they are meant to.
        x: backend.outputX
        y: backend.outputY
        width: backend.outputWidth
        height: backend.outputHeight

        // The overlay must fill the window, or its children anchor to a
        // zero-sized box and the target lands off-screen.
        CalibrationOverlay {
            anchors.fill: parent
        }
    }

    // Shortcut help.
    Popup {
        id: helpOverlay
        anchors.centerIn: parent
        width: 340
        modal: true
        padding: 20

        background: Rectangle {
            color: theme.background
            border.color: theme.accent
            border.width: 1
        }

        contentItem: ColumnLayout {
            spacing: 10
            Label {
                text: qsTr("Shortcuts")
                font.pixelSize: 16
                font.bold: true
                color: theme.foreground
            }
            Repeater {
                model: [
                    { key: "C", desc: qsTr("Calibrate") },
                    { key: "Space", desc: qsTr("Start or stop steering") },
                    { key: "P", desc: qsTr("Pause, and turn the camera off") },
                    { key: "Esc", desc: qsTr("Cancel calibration") },
                    { key: "?", desc: qsTr("Show this help") },
                    { key: "Ctrl+Q", desc: qsTr("Quit") }
                ]
                delegate: RowLayout {
                    required property var modelData
                    Layout.fillWidth: true
                    spacing: 16
                    Rectangle {
                        width: 56
                        height: 24
                        radius: Math.min(4, theme.radius)
                        color: theme.muted
                        Label {
                            anchors.centerIn: parent
                            text: modelData.key
                            color: theme.background
                            font.pixelSize: 12
                            font.bold: true
                        }
                    }
                    Label {
                        text: modelData.desc
                        color: theme.foreground
                        font.pixelSize: 13
                    }
                }
            }
        }
    }
}
