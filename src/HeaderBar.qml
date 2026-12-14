import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import QtQuick.Shapes

// The app's mark, the connection, and the controls that apply to the whole
// speaker: desktop mode, volume, mute, and the presets toggle.
Item {
    id: root
    property bool presetsOpen: true
    signal togglePresets()
    implicitHeight: 64

    readonly property string sourceName: backend.source === 1 ? "Bluetooth" : backend.source === 2 ? "USB"
                                         : backend.source === 4 ? "AUX" : ""
    readonly property bool wide: width > 1060

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 20
        anchors.rightMargin: 16
        spacing: 14

        // Mark and name.
        Rectangle {
            implicitWidth: 34
            implicitHeight: 34
            radius: Math.min(9, theme.radius)
            color: theme.accent
            Shape {
                anchors.fill: parent
                preferredRendererType: Shape.CurveRenderer
                ShapePath {
                    strokeColor: theme.accentForeground
                    strokeWidth: 2.2
                    fillColor: "transparent"
                    capStyle: ShapePath.RoundCap
                    joinStyle: ShapePath.RoundJoin
                    PathSvg { path: "M6 20 C10 20 11 10 15 10 C19 10 19 24 23 24 C26 24 27 17 28 17" }
                }
            }
        }
        Label {
            text: "XF1"
            font.pixelSize: 20
            font.weight: Font.Bold
            font.letterSpacing: 0.5
        }

        // Connection chip.
        Rectangle {
            id: chip
            Layout.leftMargin: 6
            implicitHeight: 28
            implicitWidth: chipRow.implicitWidth + 24
            radius: Math.min(14, theme.radius * 2)
            color: Qt.alpha(theme.foreground, 0.06)
            border.width: 1
            border.color: Qt.alpha(theme.foreground, 0.09)
            RowLayout {
                id: chipRow
                anchors.centerIn: parent
                spacing: 8
                Rectangle {
                    implicitWidth: 8
                    implicitHeight: 8
                    radius: 4
                    color: backend.state === "connected" ? (theme.colors.green || theme.accent)
                           : backend.state === "connecting" ? (theme.colors.yellow || theme.accent)
                           : (theme.colors.red || "#d05050")
                    SequentialAnimation on opacity {
                        running: backend.state === "connecting"
                        loops: Animation.Infinite
                        NumberAnimation { to: 0.3; duration: 500 }
                        NumberAnimation { to: 1; duration: 500 }
                    }
                }
                Label {
                    text: backend.state === "connected" ? (backend.transport === "ble" ? "Bluetooth" : "USB")
                          : backend.state === "connecting" ? qsTr("Connecting…") : qsTr("Not connected")
                    font.pixelSize: 13
                    font.weight: Font.DemiBold
                }
                Label {
                    visible: backend.state === "connected" && root.sourceName !== ""
                    text: qsTr("Input: %1").arg(root.sourceName)
                    font.pixelSize: 12
                    color: Qt.alpha(theme.foreground, 0.6)
                }
            }
        }

        // Shows while a write is on its way to the speaker.
        BusyIndicator {
            id: sync
            implicitWidth: 22
            implicitHeight: 22
            running: opacity > 0
            opacity: backend.syncing ? 0.8 : 0
            Material.accent: theme.accent
            Behavior on opacity { NumberAnimation { duration: 220 } }
            ToolTip.visible: backend.syncing && hoverSync.hovered
            ToolTip.text: qsTr("Sending to the speaker")
            HoverHandler { id: hoverSync }
        }

        Item { Layout.fillWidth: true }

        // Desktop mode.
        Label {
            visible: root.wide
            text: qsTr("Desktop mode")
            font.pixelSize: 12
            color: Qt.alpha(theme.foreground, 0.6)
        }
        SegmentedControl {
            id: modes
            padding: 13
            model: [
                { text: qsTr("Off"), value: 1,
                  tip: qsTr("Off: speakers on stands away from walls, or a neutral starting point for your own EQ.") },
                { text: qsTr("Mode 1"), value: 2,
                  tip: qsTr("Mode 1: larger desks, or placement close to a wall.") },
                { text: qsTr("Mode 2"), value: 4,
                  tip: qsTr("Mode 2: smaller desks, or placement away from walls. Fuller bass than Mode 1.") }
            ]
            current: backend.desktopMode
            onPicked: v => backend.setDesktopMode(v)
        }

        Rectangle {
            Layout.preferredWidth: 1
            Layout.preferredHeight: 28
            Layout.leftMargin: 4
            Layout.rightMargin: 4
            color: Qt.alpha(theme.foreground, 0.12)
        }

        // Mute and volume.
        IconButton {
            id: mute
            objectName: "muteButton"
            tip: backend.muted ? qsTr("Unmute (M)") : qsTr("Mute (M)")
            checkable: false
            onClicked: backend.setMuted(!backend.muted)
            contentItem: SpeakerIcon {
                size: 22
                color: backend.muted ? (theme.colors.red || theme.foreground) : theme.foreground
                level: backend.muted ? 0 : backend.volume > backend.volumeMax / 2 ? 2 : 1
            }
        }
        XfSlider {
            id: volume
            objectName: "volumeSlider"
            Layout.preferredWidth: root.wide ? 150 : 110
            from: 0
            to: Math.max(1, backend.volumeMax)
            stepSize: 1
            value: backend.volume
            opacity: backend.muted ? 0.4 : 1
            Behavior on opacity { NumberAnimation { duration: 140 } }
            onMoved: backend.setVolume(Math.round(value))
        }
        Label {
            Layout.preferredWidth: 30
            horizontalAlignment: Text.AlignRight
            text: backend.volume.toLocaleString(Qt.locale(), 'f', 0)
            font.pixelSize: 20
            font.weight: Font.DemiBold
            font.features: { "tnum": 1 }
            opacity: backend.muted ? 0.4 : 1
        }

        IconButton {
            Layout.leftMargin: 6
            objectName: "presetsToggle"
            tip: qsTr("Presets (P)")
            checked: root.presetsOpen
            onClicked: root.togglePresets()
            contentItem: Item {
                Rectangle {
                    anchors.centerIn: parent
                    width: 20
                    height: 16
                    radius: Math.min(3, theme.radius)
                    color: "transparent"
                    border.width: 1.8
                    border.color: theme.foreground
                    Rectangle {
                        anchors.right: parent.right
                        anchors.rightMargin: 6
                        width: 1.8
                        height: parent.height
                        color: theme.foreground
                    }
                }
            }
        }
    }

    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: 1
        color: Qt.alpha(theme.foreground, 0.08)
    }
}
