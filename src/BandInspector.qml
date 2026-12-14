import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import "format.js" as Fmt

// The selected band's numbers: sliders and exact fields for frequency, gain
// and Q, the filter type and enable switch, and the preamp.
Rectangle {
    id: root
    property int selected: 0
    readonly property var band: backend.bands[selected]
    readonly property var lim: backend.peqLimits
    readonly property var loc: translator.language !== "" ? Qt.locale() : Qt.locale()
    readonly property bool ok: band !== undefined

    radius: theme.radius
    color: Qt.alpha(theme.foreground, 0.04)
    border.width: 1
    border.color: Qt.alpha(theme.foreground, 0.08)
    implicitHeight: col.implicitHeight + 28
    readonly property bool narrow: width < 640

    function filterChoices() {
        const all = [
            { value: 1, text: qsTr("Peaking") },
            { value: 0x80, text: qsTr("Low shelf") },
            { value: 0x40, text: qsTr("High shelf") },
            { value: 4, text: qsTr("Low pass") },
            { value: 8, text: qsTr("Band pass") },
            { value: 0x10, text: qsTr("All pass") }]
        const mask = lim.filters !== undefined ? lim.filters : 0xff
        return all.filter(f => (mask & f.value) !== 0 || (band && band.filter === f.value))
    }
    readonly property var choices: translator.language !== "" ? filterChoices() : []

    function edit(c) { Fmt.setBand(backend, selected, c) }
    // The frequency slider is logarithmic: 0..1 across the allowed range.
    function freqToPos(f) { return Math.log(f / lim.frequencyMin) / Math.log(lim.frequencyMax / lim.frequencyMin) }
    function posToFreq(p) { return lim.frequencyMin * Math.pow(lim.frequencyMax / lim.frequencyMin, p) }
    function qToPos(v) { return Math.log(v / lim.qMin) / Math.log(lim.qMax / lim.qMin) }
    function posToQ(p) { return lim.qMin * Math.pow(lim.qMax / lim.qMin, p) }

    ColumnLayout {
        id: col
        anchors.fill: parent
        anchors.margins: 14
        spacing: 10

        // Row 1: which band, its type and switch; the preamp on the far side.
        RowLayout {
            Layout.fillWidth: true
            spacing: 12

            Rectangle {
                implicitWidth: 28
                implicitHeight: 28
                radius: 14
                color: theme.accent
                Label {
                    anchors.centerIn: parent
                    text: root.selected + 1
                    font.pixelSize: 13
                    font.weight: Font.Bold
                    color: theme.accentForeground
                }
            }
            Label {
                visible: !root.narrow
                text: qsTr("Band %1").arg(root.selected + 1)
                font.pixelSize: 15
                font.weight: Font.DemiBold
            }
            ComboBox {
                id: typeBox
                focusPolicy: Qt.NoFocus
                Layout.preferredWidth: 148
                Layout.preferredHeight: 34
                Material.roundedScale: theme.radius
                model: root.choices
                textRole: "text"
                font.pixelSize: 13
                enabled: root.ok
                currentIndex: {
                    if (!root.ok) return -1
                    for (let i = 0; i < root.choices.length; ++i)
                        if (root.choices[i].value === root.band.filter) return i
                    return -1
                }
                onActivated: i => root.edit({ filter: root.choices[i].value })
            }
            Switch {
                focusPolicy: Qt.NoFocus
                Material.roundedScale: theme.radius
                text: qsTr("Active")
                font.pixelSize: 13
                enabled: root.ok
                checked: root.ok && root.band.enabled
                onToggled: root.edit({ enabled: checked })
            }
            Item { Layout.fillWidth: true }

            Label {
                visible: !root.narrow
                text: qsTr("Preamp")
                font.pixelSize: 12
                color: Qt.alpha(theme.foreground, 0.6)
            }
            XfSlider {
                Layout.preferredWidth: 130
                Layout.minimumWidth: 40
                center: true
                from: root.lim.preampMin
                to: root.lim.preampMax
                stepSize: root.lim.preampStep
                value: backend.preamp
                onMoved: backend.setPreamp(value)
            }
            ValueField {
                kind: "gain"
                implicitWidth: root.narrow ? 74 : 86
                from: root.lim.preampMin
                to: root.lim.preampMax
                value: backend.preamp
                onCommitted: v => backend.setPreamp(v)
            }
        }

        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 1
            color: Qt.alpha(theme.foreground, 0.08)
        }

        // Row 2: the three numbers.
        RowLayout {
            Layout.fillWidth: true
            spacing: root.narrow ? 14 : 24
            enabled: root.ok
            opacity: root.ok && root.band.enabled ? 1 : 0.5
            Behavior on opacity { NumberAnimation { duration: 140 } }

            Repeater {
                model: [
                    { kind: "freq", label: qsTr("Frequency") },
                    { kind: "gain", label: qsTr("Gain") },
                    { kind: "q", label: "Q" }
                ]
                delegate: RowLayout {
                    id: param
                    required property var modelData
                    readonly property bool applies: modelData.kind !== "gain" || !root.ok || Fmt.usesGain(root.band.filter)
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    spacing: 10
                    opacity: applies ? 1 : 0.35
                    enabled: applies

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 0
                        Label {
                            text: param.modelData.label
                            font.pixelSize: 12
                            color: Qt.alpha(theme.foreground, 0.6)
                        }
                        XfSlider {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 30
                            center: param.modelData.kind === "gain"
                            from: param.modelData.kind === "gain" ? root.lim.gainMin : 0
                            to: param.modelData.kind === "gain" ? root.lim.gainMax : 1
                            stepSize: param.modelData.kind === "gain" ? root.lim.gainStep : 0
                            value: {
                                if (!root.ok) return 0
                                if (param.modelData.kind === "freq") return root.freqToPos(root.band.frequency)
                                if (param.modelData.kind === "q") return root.qToPos(root.band.q)
                                return root.band.gain
                            }
                            onMoved: {
                                if (param.modelData.kind === "freq") root.edit({ frequency: root.posToFreq(value) })
                                else if (param.modelData.kind === "q") root.edit({ q: root.posToQ(value) })
                                else root.edit({ gain: value })
                            }
                        }
                    }
                    ValueField {
                        Layout.alignment: Qt.AlignBottom
                        kind: param.modelData.kind
                        objectName: kind + "Field"
                        implicitWidth: root.narrow ? (kind === "freq" ? 84 : 74) : (kind === "freq" ? 98 : 84)
                        from: kind === "freq" ? root.lim.frequencyMin : kind === "gain" ? root.lim.gainMin : root.lim.qMin
                        to: kind === "freq" ? root.lim.frequencyMax : kind === "gain" ? root.lim.gainMax : root.lim.qMax
                        value: !root.ok ? 0 : kind === "freq" ? root.band.frequency : kind === "gain" ? root.band.gain : root.band.q
                        onCommitted: v => root.edit(kind === "freq" ? { frequency: v } : kind === "gain" ? { gain: v } : { q: v })
                    }
                }
            }
        }
    }
}
