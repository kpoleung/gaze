/* The calibration target: one circle at a time, drawn over the whole output.
 *
 * The window that hosts this lives in Main.qml; this file is only the
 * visuals, so it can be reused or moved without touching the window logic. */
import QtQuick
import QtQuick.Controls.Material

Item {
    id: overlay

    // The target the user should look at. Its position is a fraction of the
    // output, which is how the backend expresses it.
    Rectangle {
        id: target
        width: 46
        height: 46
        radius: 23
        color: "transparent"
        border.color: theme.accent
        border.width: 3

        x: overlay.width * backend.targetX - width / 2
        y: overlay.height * backend.targetY - height / 2

        Rectangle {
            anchors.centerIn: parent
            width: 14
            height: 14
            radius: 7
            color: theme.accent
        }

        SequentialAnimation on scale {
            running: overlay.visible
            loops: Animation.Infinite
            NumberAnimation { from: 1.0; to: 1.18; duration: 700; easing: Easing.InOutQuad }
            NumberAnimation { from: 1.18; to: 1.0; duration: 700; easing: Easing.InOutQuad }
        }
    }

    Label {
        anchors.centerIn: parent
        anchors.verticalCenterOffset: 90
        text: qsTr("Look at the circle")
        color: theme.foreground
        font.pixelSize: 16
    }
}
