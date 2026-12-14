import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import "format.js" as Fmt

// A numeric field that shows a formatted value ("1.2 kHz", "+2.0 dB"), takes a
// typed one, and reports it once with `committed`. Enter applies and returns
// the keyboard to the window; Escape just returns it.
TextField {
    id: field
    // "freq", "gain" or "q"
    property string kind: "gain"
    property real value: 0
    property real from: 0
    property real to: 1
    signal committed(real value)

    readonly property var loc: translator.language !== "" ? Qt.locale() : Qt.locale()

    function format(v) {
        if (kind === "freq") return Fmt.freq(v, loc)
        if (kind === "q") return Fmt.q(v, loc)
        return Fmt.gain(v, loc)
    }
    function refresh() { dirty = false; text = format(value) }

    onValueChanged: if (!activeFocus) refresh()
    onLocChanged: refresh()
    Component.onCompleted: refresh()

    selectByMouse: true
    horizontalAlignment: TextInput.AlignLeft
    font.pixelSize: 15
    font.weight: Font.DemiBold
    font.features: { "tnum": 1 }
    color: theme.foreground
    selectedTextColor: theme.accentForeground
    selectionColor: theme.accent
    implicitWidth: 92
    implicitHeight: 34
    leftPadding: 10
    rightPadding: 10
    topPadding: 0
    bottomPadding: 0
    verticalAlignment: TextInput.AlignVCenter
    Material.roundedScale: theme.radius

    background: Rectangle {
        radius: Math.min(6, theme.radius)
        color: field.activeFocus ? Qt.alpha(theme.accent, 0.10)
               : field.hovered ? Qt.alpha(theme.foreground, 0.09) : Qt.alpha(theme.foreground, 0.05)
        border.width: 1
        border.color: field.activeFocus ? theme.accent : Qt.alpha(theme.foreground, 0.10)
        Behavior on color { ColorAnimation { duration: 120 } }
        Behavior on border.color { ColorAnimation { duration: 120 } }
    }

    onActiveFocusChanged: {
        if (activeFocus) Qt.callLater(selectAll)
        else refresh()
    }
    // Only text the user typed is applied, never a formatted (rounded) value read back.
    property bool dirty: false
    onTextEdited: dirty = true
    onEditingFinished: {
        if (!dirty) return
        dirty = false
        const v = Fmt.parse(text, loc)
        if (!isNaN(v)) committed(Fmt.clamp(v, from, to))
        refresh()
    }
    function leave() { Window.window.contentItem.forceActiveFocus() }
    Keys.onReturnPressed: { editingFinished(); leave() }
    Keys.onEnterPressed: { editingFinished(); leave() }
    Keys.onEscapePressed: { refresh(); leave() }
}
