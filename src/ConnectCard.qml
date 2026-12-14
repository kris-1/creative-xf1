import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Shown over the blurred window while there is no connection to the speaker:
// what is wrong, in words, and the way to try again.
Item {
    id: root
    readonly property string connState: backend.state
    readonly property string problem: backend.problem
    readonly property bool busy: connState === "connecting"

    readonly property string headline: {
        if (busy) return qsTr("Connecting…")
        if (connState === "error") {
            switch (problem) {
            case "noDevice": return qsTr("No speaker found")
            case "hidPermission": return qsTr("No permission to use the USB port")
            case "bluetoothOff": return qsTr("Bluetooth is off")
            case "bluetoothMissing": return qsTr("Bluetooth is not available")
            case "timeout": return qsTr("The speaker stopped answering")
            default: return qsTr("Connection failed")
            }
        }
        return qsTr("Not connected")
    }
    readonly property string explanation: {
        if (busy) return qsTr("Looking for the Creative XF1.")
        if (connState === "error") {
            switch (problem) {
            case "noDevice": return qsTr("Plug the XF1 in over USB, or switch it on within Bluetooth range, then try again.")
            case "hidPermission": return qsTr("The speaker is plugged in, but this user may not open it. Install the udev rule described in the README, replug the cable and connect again.")
            case "bluetoothOff": return qsTr("Turn Bluetooth on, or plug the speaker in over USB.")
            case "bluetoothMissing": return qsTr("No Bluetooth adapter or BlueZ service was found. Use the USB cable instead.")
            case "timeout": return qsTr("Check the cable or move closer to the speaker, then connect again.")
            default: return qsTr("Something went wrong while talking to the speaker.")
            }
        }
        return qsTr("Connect the Creative XF1 over USB or Bluetooth to shape its sound.")
    }

    Rectangle {
        anchors.fill: parent
        color: Qt.alpha(theme.background, 0.55)
    }

    Rectangle {
        id: card
        objectName: "connectCard"
        anchors.centerIn: parent
        width: Math.min(440, parent.width - 48)
        implicitHeight: col.implicitHeight + 64
        height: implicitHeight
        radius: theme.radius
        color: theme.background
        border.width: 1
        border.color: Qt.alpha(theme.foreground, 0.14)

        ColumnLayout {
            id: col
            anchors.fill: parent
            anchors.margins: 32
            spacing: 14

            Item {
                Layout.alignment: Qt.AlignHCenter
                implicitWidth: 72
                implicitHeight: 72
                Rectangle {
                    anchors.fill: parent
                    radius: 36
                    color: Qt.alpha(theme.accent, 0.14)
                }
                SpeakerIcon {
                    anchors.centerIn: parent
                    size: 34
                    level: root.busy ? 2 : 0
                    color: theme.accent
                    opacity: root.busy ? 0.4 : 1
                }
                BusyIndicator {
                    anchors.centerIn: parent
                    width: 72
                    height: 72
                    running: root.busy
                    visible: root.busy
                    Material.accent: theme.accent
                }
            }

            Label {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                text: root.headline
                font.pixelSize: 22
                font.weight: Font.DemiBold
                wrapMode: Text.Wrap
            }
            Label {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                text: root.explanation
                wrapMode: Text.Wrap
                color: Qt.alpha(theme.foreground, 0.7)
                font.pixelSize: 14
            }
            Rectangle {
                Layout.fillWidth: true
                visible: root.connState === "error" && backend.problemDetail !== ""
                implicitHeight: detail.implicitHeight + 16
                radius: Math.min(6, theme.radius)
                color: Qt.alpha(theme.foreground, 0.06)
                TextEdit {
                    id: detail
                    anchors.fill: parent
                    anchors.margins: 8
                    readOnly: true
                    selectByMouse: true
                    wrapMode: TextEdit.Wrap
                    text: backend.problemDetail
                    font.family: "monospace"
                    font.pixelSize: 12
                    color: Qt.alpha(theme.foreground, 0.75)
                    selectionColor: theme.accent
                    selectedTextColor: theme.accentForeground
                }
            }

            RowLayout {
                Layout.alignment: Qt.AlignHCenter
                Layout.topMargin: 8
                spacing: 12
                Label {
                    text: qsTr("Connect via")
                    font.pixelSize: 13
                    color: Qt.alpha(theme.foreground, 0.6)
                }
                SegmentedControl {
                    model: [
                        { text: qsTr("Auto"), value: "auto" },
                        { text: "USB", value: "usb" },
                        { text: "Bluetooth", value: "ble" }
                    ]
                    current: backend.preferredTransport
                    onPicked: v => backend.preferredTransport = v
                }
            }

            Button {
                id: connect
                objectName: "connectButton"
                Layout.alignment: Qt.AlignHCenter
                Layout.preferredWidth: 180
                Layout.preferredHeight: 44
                focusPolicy: Qt.NoFocus
                highlighted: true
                enabled: !root.busy
                text: qsTr("Connect")
                Material.roundedScale: theme.radius
                onClicked: backend.connectDevice()
                contentItem: Label {
                    text: connect.text
                    font.pixelSize: 15
                    font.weight: Font.DemiBold
                    color: theme.accentForeground
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
            }
            Label {
                Layout.alignment: Qt.AlignHCenter
                text: qsTr("Press R to try again")
                font.pixelSize: 12
                color: Qt.alpha(theme.foreground, 0.5)
            }
        }
    }
}
