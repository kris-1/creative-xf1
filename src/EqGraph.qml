import QtQuick
import QtQuick.Controls
import QtQuick.Shapes
import "format.js" as Fmt

// The frequency response: log frequency across, dB up, the total curve, the
// selected band's own curve, and a draggable node for each band.
Item {
    id: root
    property int selected: 0
    signal select(int index)

    readonly property bool active: backend.peqEnabled
    readonly property var bands: backend.bands
    readonly property var limits: backend.peqLimits
    readonly property var loc: translator.language !== "" ? Qt.locale() : Qt.locale()
    readonly property color muted: Qt.alpha(theme.foreground, 0.55)
    readonly property color warn: theme.colors.yellow || "#e0a030"
    readonly property real range: 12

    // Plot margins: room for the dB labels on the left and the Hz labels below.
    readonly property real padL: 46
    readonly property real padR: 18
    readonly property real padT: 16
    readonly property real padB: 28
    readonly property real plotW: Math.max(10, width - padL - padR)
    readonly property real plotH: Math.max(10, height - padT - padB)

    // The graph reads left to right in every language: low frequencies on the left.
    LayoutMirroring.enabled: false
    LayoutMirroring.childrenInherit: true

    function xOf(f) { return plotW * Math.log(f / 20) / Math.log(1000) }
    function fOf(x) { return 20 * Math.pow(1000, x / plotW) }
    function yOf(g) { return plotH * (range - g) / (2 * range) }
    function gOf(y) { return range - 2 * range * y / plotH }

    readonly property var gridFreqs: [
        [20, "20"], [50, "50"], [100, "100"], [200, "200"], [500, "500"],
        [1000, "1k"], [2000, "2k"], [5000, "5k"], [10000, "10k"], [20000, "20k"]]
    readonly property var minorFreqs: [30, 40, 60, 70, 80, 90, 300, 400, 600, 700, 800, 900,
                                       3000, 4000, 6000, 7000, 8000, 9000, 15000]

    // --- Animated curves ----------------------------------------------------
    property var freqs: backend.curveFrequencies
    property var shownCurve: []
    property var shownBand: []
    property var fromCurve: []
    property var fromBand: []
    property var toCurve: []
    property var toBand: []
    property real blend: 1
    property bool dragging: false

    function retarget() {
        const c = backend.curve
        const all = backend.bandCurves
        const b = all[selected] || []
        toCurve = c
        toBand = b
        // A drag follows the pointer exactly; anything else eases over.
        if (dragging || shownCurve.length !== c.length) {
            anim.stop()
            shownCurve = c
            shownBand = b
            return
        }
        fromCurve = shownCurve
        fromBand = shownBand.length === b.length ? shownBand : b
        anim.restart()
    }
    onSelectedChanged: retarget()
    Component.onCompleted: retarget()
    Connections {
        target: backend
        function onCurveChanged() { root.retarget() }
    }
    NumberAnimation {
        id: anim
        target: root
        property: "blend"
        from: 0
        to: 1
        duration: 250
        easing.type: Easing.OutCubic
    }
    // The total and the band curves can arrive separately (the total first,
    // while the bands are still being read), so each one eases only from a
    // curve of its own length, and the end of the animation lands exactly
    // on the targets: a NaN from a missing point would otherwise stick.
    function lerp(from, to, t) {
        if (from.length !== to.length) return to
        const out = new Array(to.length)
        for (let i = 0; i < to.length; ++i)
            out[i] = from[i] + (to[i] - from[i]) * t
        return out
    }
    onBlendChanged: {
        if (blend >= 1) {
            shownCurve = toCurve
            shownBand = toBand
            return
        }
        shownCurve = lerp(fromCurve, toCurve, blend)
        shownBand = lerp(fromBand, toBand, blend)
    }

    function polyline(values, w, h, close) {
        const n = values.length
        const pts = new Array(close ? n + 2 : n)
        for (let i = 0; i < n; ++i)
            pts[i] = Qt.point(xOf(freqs[i]), yOf(values[i]))
        if (close) {
            pts[n] = Qt.point(xOf(freqs[n - 1]), yOf(0))
            pts[n + 1] = Qt.point(xOf(freqs[0]), yOf(0))
        }
        return pts
    }
    readonly property var linePts: polyline(shownCurve, plotW, plotH, false)
    readonly property var fillPts: polyline(shownCurve, plotW, plotH, true)
    readonly property var bandPts: polyline(shownBand, plotW, plotH, true)
    // While bypassed: the curve the equalizer would give, dashed.
    readonly property var enabledPts: active || freqs.length !== backend.enabledCurve.length
                                      ? [] : polyline(backend.enabledCurve, plotW, plotH, false)

    // --- Axes ---------------------------------------------------------------
    Repeater {
        model: [12, 6, 0, -6, -12]
        delegate: Label {
            required property int modelData
            x: 0
            width: root.padL - 10
            y: root.padT + root.yOf(modelData) - height / 2
            horizontalAlignment: Text.AlignRight
            text: modelData === 0 ? "0 dB" : (modelData > 0 ? "+" : "") + modelData
            font.pixelSize: 11
            font.weight: modelData === 0 ? Font.DemiBold : Font.Normal
            color: modelData === 0 ? Qt.alpha(theme.foreground, 0.8) : root.muted
        }
    }
    Repeater {
        model: root.gridFreqs
        delegate: Label {
            required property var modelData
            x: root.padL + root.xOf(modelData[0]) - width / 2
            y: root.padT + root.plotH + 8
            text: modelData[1]
            font.pixelSize: 11
            color: root.muted
        }
    }

    // --- Plot ---------------------------------------------------------------
    Item {
        id: plot
        x: root.padL
        y: root.padT
        width: root.plotW
        height: root.plotH

        // Dimmed while the equalizer is bypassed.
        opacity: root.active ? 1 : 0.4
        Behavior on opacity { NumberAnimation { duration: 200 } }

        Item {
            anchors.fill: parent
            clip: true

            Rectangle {
                anchors.fill: parent
                radius: Math.min(6, theme.radius)
                color: Qt.alpha(theme.foreground, 0.025)
                border.width: 1
                border.color: Qt.alpha(theme.foreground, 0.07)
            }

            Repeater {
                model: root.minorFreqs
                delegate: Rectangle {
                    required property int modelData
                    x: root.xOf(modelData)
                    width: 1
                    height: plot.height
                    color: Qt.alpha(theme.foreground, 0.035)
                }
            }
            Repeater {
                model: root.gridFreqs
                delegate: Rectangle {
                    required property var modelData
                    x: root.xOf(modelData[0])
                    width: 1
                    height: plot.height
                    color: Qt.alpha(theme.foreground, 0.075)
                }
            }
            Repeater {
                model: [12, 6, 0, -6, -12]
                delegate: Rectangle {
                    required property int modelData
                    y: root.yOf(modelData)
                    width: plot.width
                    height: modelData === 0 ? 2 : 1
                    color: Qt.alpha(theme.foreground, modelData === 0 ? 0.28 : 0.075)
                }
            }

            Shape {
                anchors.fill: parent
                preferredRendererType: Shape.CurveRenderer

                // The selected band on its own.
                ShapePath {
                    strokeWidth: 1
                    strokeColor: Qt.alpha(theme.accent, 0.5)
                    fillColor: Qt.alpha(theme.accent, 0.15)
                    PathPolyline { path: root.bandPts }
                }
                // Bypassed: what the equalizer would do, dashed over the flat
                // line of what plays, so the switch's effect shows.
                ShapePath {
                    strokeWidth: 2
                    strokeColor: root.enabledPts.length ? theme.accent : "transparent"
                    fillColor: "transparent"
                    strokeStyle: ShapePath.DashLine
                    dashPattern: [3, 2.5]
                    joinStyle: ShapePath.RoundJoin
                    capStyle: ShapePath.FlatCap
                    PathPolyline { path: root.enabledPts }
                }
                // The total response: fill toward the 0 dB line, soft glow, line.
                ShapePath {
                    strokeColor: "transparent"
                    fillGradient: LinearGradient {
                        x1: 0
                        y1: 0
                        x2: 0
                        y2: root.plotH
                        GradientStop { position: 0; color: Qt.alpha(theme.accent, 0.40) }
                        GradientStop { position: 0.5; color: Qt.alpha(theme.accent, 0.0) }
                        GradientStop { position: 1; color: Qt.alpha(theme.accent, 0.40) }
                    }
                    PathPolyline { path: root.fillPts }
                }
                ShapePath {
                    strokeWidth: 8
                    strokeColor: Qt.alpha(theme.accent, 0.16)
                    fillColor: "transparent"
                    joinStyle: ShapePath.RoundJoin
                    capStyle: ShapePath.RoundCap
                    PathPolyline { path: root.linePts }
                }
                ShapePath {
                    strokeWidth: 2.5
                    strokeColor: theme.accent
                    fillColor: "transparent"
                    joinStyle: ShapePath.RoundJoin
                    capStyle: ShapePath.RoundCap
                    PathPolyline { path: root.linePts }
                }
            }

            // Hairline under the pointer.
            Rectangle {
                visible: hover.hovered && !root.dragging
                x: hover.point.position.x
                width: 1
                height: plot.height
                color: Qt.alpha(theme.foreground, 0.22)
            }
        }

        HoverHandler { id: hover }

        // Frequency and level under the pointer.
        Label {
            id: readout
            visible: hover.hovered && !root.dragging
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 10
            readonly property real f: root.fOf(hover.point.position.x)
            readonly property real db: {
                const n = root.shownCurve.length
                if (n === 0) return 0
                const i = Math.max(0, Math.min(n - 1, Math.round(Math.log(f / 20) / Math.log(1000) * (n - 1))))
                return root.shownCurve[i]
            }
            text: Fmt.freq(f, root.loc) + "   " + Fmt.gain(db, root.loc)
            font.pixelSize: 12
            font.features: { "tnum": 1 }
            color: Qt.alpha(theme.foreground, 0.75)
        }

        // Bypassed badge.
        Rectangle {
            visible: !root.active
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.top: parent.top
            anchors.topMargin: 12
            implicitWidth: badge.implicitWidth + 24
            implicitHeight: 26
            radius: Math.min(13, theme.radius * 2)
            color: Qt.alpha(root.warn, 0.18)
            border.width: 1
            border.color: Qt.alpha(root.warn, 0.7)
            // The plot is dimmed; the badge is not.
            opacity: 1 / Math.max(0.01, plot.opacity)
            Label {
                id: badge
                anchors.centerIn: parent
                text: qsTr("Bypassed")
                font.pixelSize: 12
                font.weight: Font.DemiBold
                color: root.warn
            }
        }

        // --- Nodes ----------------------------------------------------------
        // One node per band, by count: every edit replaces the bands list,
        // and a model of the list itself would rebuild the node being
        // dragged under the pointer, ending the drag after one step.
        Repeater {
            model: root.bands.length
            delegate: Item {
                id: node
                objectName: "node" + index
                required property int index
                readonly property var modelData: root.bands[index] || ({ frequency: 1000, gain: 0, q: 1, filter: 1, enabled: false })
                readonly property bool sel: index === root.selected
                readonly property bool gainful: Fmt.usesGain(modelData.filter)
                readonly property bool lit: area.containsMouse || area.pressed
                width: 38
                height: 38
                x: root.xOf(modelData.frequency) - width / 2
                y: root.yOf(gainful ? modelData.gain : 0) - height / 2
                z: area.pressed ? 30 : sel ? 20 : lit ? 10 : 1

                // Soft ring behind the selected node.
                Rectangle {
                    anchors.centerIn: parent
                    width: node.sel ? 38 : 0
                    height: width
                    radius: width / 2
                    color: Qt.alpha(theme.accent, 0.22)
                    Behavior on width { NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }
                }
                Rectangle {
                    id: dot
                    anchors.centerIn: parent
                    width: (node.sel ? 26 : 20) * (node.lit ? 1.12 : 1)
                    height: width
                    radius: width / 2
                    color: node.modelData.enabled ? theme.accent : theme.background
                    border.width: 2
                    border.color: theme.accent
                    Behavior on width { NumberAnimation { duration: 120; easing.type: Easing.OutCubic } }
                    Label {
                        anchors.centerIn: parent
                        text: node.index + 1
                        font.pixelSize: node.sel ? 12 : 11
                        font.weight: Font.Bold
                        color: node.modelData.enabled ? theme.accentForeground : theme.accent
                    }
                }

                // Value tag while hovering or dragging.
                Rectangle {
                    visible: node.lit
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: node.y > 54 ? -height - 2 : parent.height + 2
                    implicitWidth: tag.implicitWidth + 16
                    implicitHeight: 24
                    radius: Math.min(6, theme.radius)
                    color: theme.background
                    border.width: 1
                    border.color: Qt.alpha(theme.accent, 0.6)
                    Label {
                        id: tag
                        anchors.centerIn: parent
                        text: Fmt.freq(node.modelData.frequency, root.loc)
                              + (node.gainful ? "  " + Fmt.gain(node.modelData.gain, root.loc) : "")
                        font.pixelSize: 12
                        font.features: { "tnum": 1 }
                    }
                }

                MouseArea {
                    id: area
                    anchors.fill: parent
                    hoverEnabled: true
                    preventStealing: true
                    cursorShape: pressed ? Qt.ClosedHandCursor : Qt.PointingHandCursor
                    property point grab

                    onPressed: mouse => {
                        root.select(node.index)
                        root.dragging = true
                        const p = mapToItem(plot, mouse.x, mouse.y)
                        grab = Qt.point(p.x - (node.x + node.width / 2), p.y - (node.y + node.height / 2))
                    }
                    onPositionChanged: mouse => {
                        if (!pressed) return
                        const p = mapToItem(plot, mouse.x, mouse.y)
                        const c = { frequency: root.fOf(p.x - grab.x) }
                        if (node.gainful) c.gain = Math.round(root.gOf(p.y - grab.y) * 10) / 10
                        Fmt.setBand(backend, node.index, c)
                    }
                    onReleased: root.dragging = false
                    onCanceled: root.dragging = false
                    onDoubleClicked: Fmt.setBand(backend, node.index, { gain: 0 })
                    onWheel: wheel => {
                        root.select(node.index)
                        const step = wheel.angleDelta.y > 0 ? 1.12 : 1 / 1.12
                        Fmt.setBand(backend, node.index, { q: node.modelData.q * step })
                        wheel.accepted = true
                    }
                }
            }
        }
    }
}
