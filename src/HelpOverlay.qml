import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Every shortcut, in groups.
Popup {
    id: help
    objectName: "help"
    property bool rtl: false
    anchors.centerIn: Overlay.overlay
    modal: true
    focus: true
    padding: 28
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    // Dims the window in the theme's own color, light or dark.
    Overlay.modal: Rectangle { color: Qt.alpha(theme.background, 0.72) }
    background: Rectangle {
        color: theme.background
        border.width: 1
        border.color: Qt.alpha(theme.foreground, 0.16)
        radius: theme.radius
    }

    readonly property var groups: [
        { title: qsTr("Bands"), items: [
            { keys: ["1", "…", "9", "0"], text: qsTr("Select band 1–10") },
            { keys: ["←", "→"], text: qsTr("Frequency (Shift: fine)") },
            { keys: ["↑", "↓"], text: qsTr("Gain 0.5 dB (Shift: 0.1 dB)") },
            { keys: ["[", "]"], text: qsTr("Q down / up") },
            { keys: ["Space"], text: qsTr("Equalizer on / off (compare)") }
        ] },
        { title: qsTr("Sound"), items: [
            { keys: ["M"], text: qsTr("Mute") },
            { keys: ["+", "−"], text: qsTr("Volume up / down") },
            { keys: ["D"], text: qsTr("Cycle desktop mode") }
        ] },
        { title: qsTr("Window"), items: [
            { keys: ["P"], text: qsTr("Show or hide presets") },
            { keys: ["/", "Ctrl+F"], text: qsTr("Search presets (Esc leaves)") },
            { keys: ["R"], text: qsTr("Reconnect") },
            { keys: ["?"], text: qsTr("Show or hide the shortcuts") },
            { keys: ["Q"], text: qsTr("Quit") }
        ] }
    ]

    contentItem: ColumnLayout {
        spacing: 18
        // A popup is not an Item and doesn't inherit the window's mirroring,
        // so its content opts in.
        LayoutMirroring.enabled: help.rtl
        LayoutMirroring.childrenInherit: true

        Label {
            text: qsTr("Keyboard shortcuts")
            font.pixelSize: 20
            font.weight: Font.DemiBold
        }

        RowLayout {
            spacing: 48
            Repeater {
                model: help.groups.slice(0, 1)
                delegate: groupBlock
            }
            ColumnLayout {
                Layout.alignment: Qt.AlignTop
                spacing: 18
                Repeater {
                    model: help.groups.slice(1)
                    delegate: groupBlock
                }
            }
        }

        Label {
            Layout.fillWidth: true
            Layout.preferredWidth: 0
            wrapMode: Text.Wrap
            text: qsTr("An independent project, not affiliated with Creative Technology Ltd. It only changes the equalizer, volume, mute and desktop mode, never the firmware.")
            font.pixelSize: 11
            opacity: 0.6
        }
    }

    Component {
        id: groupBlock
        ColumnLayout {
            id: group
            required property var modelData
            Layout.alignment: Qt.AlignTop
            spacing: 8
            Label {
                text: group.modelData.title.toUpperCase()
                font.pixelSize: 11
                font.weight: Font.DemiBold
                font.letterSpacing: 1
                color: theme.accent
            }
            Repeater {
                model: group.modelData.items
                delegate: RowLayout {
                    id: line
                    required property var modelData
                    spacing: 12
                    Row {
                        Layout.preferredWidth: 112
                        spacing: 4
                        Repeater {
                            model: line.modelData.keys
                            delegate: Rectangle {
                                id: cap
                                required property string modelData
                                width: Math.max(24, capText.implicitWidth + 12)
                                height: 24
                                radius: Math.min(5, theme.radius)
                                color: Qt.alpha(theme.foreground, 0.08)
                                border.width: 1
                                border.color: Qt.alpha(theme.foreground, 0.16)
                                Label {
                                    id: capText
                                    anchors.centerIn: parent
                                    text: cap.modelData
                                    font.pixelSize: 12
                                    font.weight: Font.DemiBold
                                }
                            }
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        text: line.modelData.text
                        font.pixelSize: 13
                    }
                }
            }
        }
    }
}
