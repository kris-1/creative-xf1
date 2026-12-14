import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Effects
import QtQuick.Layouts
import "format.js" as Fmt

ApplicationWindow {
    id: win
    width: 1180
    height: 760
    minimumWidth: 900
    minimumHeight: 600
    visible: true
    title: "Creative XF1 for Linux"
    color: theme.background

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    readonly property bool connected: backend.state === "connected"

    // The band the keys and the inspector act on (0-based).
    property int selected: 0
    // The presets panel starts closed in a narrow window.
    property bool presetsOpen: width >= 1100
    Component.onCompleted: presetsOpen = width >= 1100

    // Single keys give way to a text field that has the keyboard, and to the
    // help; the band and sound keys also wait for a connection.
    readonly property bool typing: activeFocusItem !== null && activeFocusItem !== undefined
                                   && activeFocusItem.hasOwnProperty("cursorPosition")
    readonly property bool free: !typing && !help.opened
    readonly property bool live: free && connected

    function edit(c) { Fmt.setBand(backend, selected, c) }
    function nudgeGain(d) {
        const b = backend.bands[selected]
        if (b) edit({ gain: Math.round((b.gain + d) * 10) / 10 })
    }
    function nudgeFrequency(f) {
        const b = backend.bands[selected]
        if (b) edit({ frequency: b.frequency * f })
    }
    function nudgeQ(f) {
        const b = backend.bands[selected]
        if (b) edit({ q: b.q * f })
    }
    function cycleMode() {
        const order = [1, 2, 4]
        const i = order.indexOf(backend.desktopMode)
        backend.setDesktopMode(order[(i + 1) % order.length])
    }
    function openSearch() {
        presetsOpen = true
        panel.focusSearch()
    }
    function presetTitle(name) { return name === "Custom" ? qsTr("Custom") : name }

    Shortcut { sequence: "?"; enabled: !win.typing; onActivated: help.opened ? help.close() : help.open() }
    Shortcut { sequence: "Q"; enabled: !win.typing; onActivated: Qt.quit() }
    Shortcut { sequence: "R"; enabled: win.free && !win.connected && backend.state !== "connecting"; onActivated: backend.connectDevice() }
    Shortcut { sequence: "P"; enabled: win.live; onActivated: win.presetsOpen = !win.presetsOpen }
    Shortcut { sequence: "/"; enabled: win.live; onActivated: win.openSearch() }
    Shortcut { sequence: "Ctrl+F"; enabled: win.connected; onActivated: win.openSearch() }
    Shortcut { sequence: "Space"; enabled: win.live; onActivated: backend.setPeqEnabled(!backend.peqEnabled) }
    Shortcut { sequence: "M"; enabled: win.live; onActivated: backend.setMuted(!backend.muted) }
    Shortcut { sequences: ["+", "="]; enabled: win.live; onActivated: backend.setVolume(backend.volume + 1) }
    Shortcut { sequence: "-"; enabled: win.live; onActivated: backend.setVolume(backend.volume - 1) }
    Shortcut { sequence: "D"; enabled: win.live; onActivated: win.cycleMode() }
    Shortcut { sequence: "Left"; enabled: win.live; onActivated: win.nudgeFrequency(1 / 1.0595) }
    Shortcut { sequence: "Right"; enabled: win.live; onActivated: win.nudgeFrequency(1.0595) }
    Shortcut { sequence: "Shift+Left"; enabled: win.live; onActivated: win.nudgeFrequency(1 / 1.0116) }
    Shortcut { sequence: "Shift+Right"; enabled: win.live; onActivated: win.nudgeFrequency(1.0116) }
    Shortcut { sequence: "Up"; enabled: win.live; onActivated: win.nudgeGain(0.5) }
    Shortcut { sequence: "Down"; enabled: win.live; onActivated: win.nudgeGain(-0.5) }
    Shortcut { sequence: "Shift+Up"; enabled: win.live; onActivated: win.nudgeGain(0.1) }
    Shortcut { sequence: "Shift+Down"; enabled: win.live; onActivated: win.nudgeGain(-0.1) }
    Shortcut { sequence: "["; enabled: win.live; onActivated: win.nudgeQ(1 / 1.12) }
    Shortcut { sequence: "]"; enabled: win.live; onActivated: win.nudgeQ(1.12) }
    Shortcut { sequence: "1"; enabled: win.live && backend.bands.length > 0; onActivated: win.selected = 0 }
    Shortcut { sequence: "2"; enabled: win.live && backend.bands.length > 1; onActivated: win.selected = 1 }
    Shortcut { sequence: "3"; enabled: win.live && backend.bands.length > 2; onActivated: win.selected = 2 }
    Shortcut { sequence: "4"; enabled: win.live && backend.bands.length > 3; onActivated: win.selected = 3 }
    Shortcut { sequence: "5"; enabled: win.live && backend.bands.length > 4; onActivated: win.selected = 4 }
    Shortcut { sequence: "6"; enabled: win.live && backend.bands.length > 5; onActivated: win.selected = 5 }
    Shortcut { sequence: "7"; enabled: win.live && backend.bands.length > 6; onActivated: win.selected = 6 }
    Shortcut { sequence: "8"; enabled: win.live && backend.bands.length > 7; onActivated: win.selected = 7 }
    Shortcut { sequence: "9"; enabled: win.live && backend.bands.length > 8; onActivated: win.selected = 8 }
    Shortcut { sequence: "0"; enabled: win.live && backend.bands.length > 9; onActivated: win.selected = 9 }

    // Right-to-left languages mirror the window; the Translator sets the
    // application's layout direction.
    Item {
        id: stage
        anchors.fill: parent
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true

        // The whole interface; blurred and inert until the speaker answers.
        Item {
            id: content
            anchors.fill: parent
            enabled: win.connected
            layer.enabled: !win.connected
            layer.effect: MultiEffect {
                blurEnabled: true
                blur: 1
                blurMax: 40
                saturation: -0.3
            }

            ColumnLayout {
                anchors.fill: parent
                spacing: 0

                HeaderBar {
                    Layout.fillWidth: true
                    presetsOpen: win.presetsOpen
                    onTogglePresets: win.presetsOpen = !win.presetsOpen
                }

                RowLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    spacing: 0

                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Layout.margins: 20
                        Layout.topMargin: 14
                        spacing: 12

                        // Which preset, and the equalizer's own switch.
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 12
                            ColumnLayout {
                                spacing: 0
                                Label {
                                    text: qsTr("Preset")
                                    font.pixelSize: 12
                                    color: Qt.alpha(theme.foreground, 0.55)
                                }
                                Label {
                                    objectName: "presetName"
                                    text: win.presetTitle(backend.presetName)
                                    font.pixelSize: 30
                                    font.weight: Font.DemiBold
                                    elide: Text.ElideRight
                                    Layout.maximumWidth: 420
                                }
                            }
                            Item { Layout.fillWidth: true }
                            Label {
                                text: qsTr("Equalizer")
                                font.pixelSize: 13
                                color: Qt.alpha(theme.foreground, 0.7)
                            }
                            Switch {
                                objectName: "peqSwitch"
                                focusPolicy: Qt.NoFocus
                                Material.roundedScale: theme.radius
                                checked: backend.peqEnabled
                                onToggled: backend.setPeqEnabled(checked)
                                ToolTip.visible: hovered
                                ToolTip.delay: 500
                                ToolTip.text: qsTr("Turn the equalizer off to compare (Space)")
                            }
                        }

                        EqGraph {
                            objectName: "graph"
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            Layout.minimumHeight: 160
                            selected: win.selected
                            onSelect: i => win.selected = i
                        }

                        BandStrip {
                            objectName: "strip"
                            Layout.fillWidth: true
                            Layout.preferredHeight: 92
                            Layout.maximumHeight: 92
                            selected: win.selected
                            onSelect: i => win.selected = i
                        }

                        BandInspector {
                            objectName: "inspector"
                            Layout.fillWidth: true
                            selected: win.selected
                        }
                    }

                    PresetPanel {
                        id: panel
                        objectName: "presetPanel"
                        Layout.preferredWidth: win.presetsOpen ? 280 : 0
                        Layout.fillHeight: true
                        visible: Layout.preferredWidth > 1
                        clip: true
                        Behavior on Layout.preferredWidth { NumberAnimation { duration: 200; easing.type: Easing.OutCubic } }
                    }
                }
            }
        }

        // Dims the blurred interface, then the card on top.
        ConnectCard {
            anchors.fill: parent
            visible: opacity > 0
            opacity: win.connected ? 0 : 1
            Behavior on opacity { NumberAnimation { duration: 220 } }
        }
    }

    HelpOverlay {
        id: help
        rtl: win.rightToLeft
    }
}
