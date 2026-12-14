import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "format.js" as Fmt

// One compact card per band; the selected one is lit in the accent.
RowLayout {
    id: root
    property int selected: 0
    signal select(int index)
    readonly property var loc: translator.language !== "" ? Qt.locale() : Qt.locale()
    spacing: 6
    // Like the graph above it, the bands run low to high from the left in every language.
    LayoutMirroring.enabled: false
    LayoutMirroring.childrenInherit: true

    Repeater {
        model: backend.bands
        delegate: Rectangle {
            id: card
            required property var modelData
            required property int index
            readonly property bool sel: index === root.selected
            readonly property bool on: modelData.enabled
            readonly property bool compact: width < 74
            Layout.fillWidth: true
            Layout.preferredWidth: 1
            Layout.fillHeight: true
            radius: Math.min(8, theme.radius)
            color: sel ? Qt.alpha(theme.accent, 0.14)
                   : Qt.alpha(theme.foreground, tap.pressed ? 0.09 : hover.hovered ? 0.075 : 0.04)
            border.width: sel ? 1.5 : 1
            border.color: sel ? theme.accent : Qt.alpha(theme.foreground, hover.hovered ? 0.16 : 0.08)
            Behavior on color { ColorAnimation { duration: 140 } }
            Behavior on border.color { ColorAnimation { duration: 140 } }

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: card.compact ? 6 : 8
                spacing: 1
                opacity: card.on ? 1 : 0.45
                Behavior on opacity { NumberAnimation { duration: 140 } }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 0
                    Label {
                        text: card.index + 1
                        font.pixelSize: 12
                        font.weight: Font.Bold
                        color: card.sel ? theme.accent : Qt.alpha(theme.foreground, 0.55)
                    }
                    Item { Layout.fillWidth: true }
                    FilterGlyph {
                        visible: !card.compact
                        filter: card.modelData.filter
                        color: card.sel ? theme.accent : Qt.alpha(theme.foreground, 0.6)
                    }
                }
                Item { Layout.fillHeight: true; Layout.minimumHeight: 2 }
                Label {
                    Layout.fillWidth: true
                    text: Fmt.freq(card.modelData.frequency, root.loc)
                    font.pixelSize: 13
                    fontSizeMode: Text.HorizontalFit
                    minimumPixelSize: 8
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
                }
                Label {
                    Layout.fillWidth: true
                    visible: Fmt.usesGain(card.modelData.filter)
                    text: Fmt.gain(card.modelData.gain, root.loc, !card.compact)
                    font.pixelSize: 12
                    fontSizeMode: Text.HorizontalFit
                    minimumPixelSize: 8
                    font.features: { "tnum": 1 }
                    color: card.modelData.gain === 0 ? Qt.alpha(theme.foreground, 0.55) : theme.accent
                }
                Label {
                    Layout.fillWidth: true
                    visible: !Fmt.usesGain(card.modelData.filter)
                    text: "—"
                    font.pixelSize: 12
                    color: Qt.alpha(theme.foreground, 0.4)
                }
                Label {
                    Layout.fillWidth: true
                    text: "Q " + Fmt.q(card.modelData.q, root.loc)
                    font.pixelSize: 11
                    fontSizeMode: Text.HorizontalFit
                    minimumPixelSize: 8
                    elide: Text.ElideRight
                    color: Qt.alpha(theme.foreground, 0.55)
                }
            }
            HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
            TapHandler { id: tap; onTapped: root.select(card.index) }
        }
    }
}
