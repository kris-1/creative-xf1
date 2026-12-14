import QtQuick
import QtQuick.Controls

// A row of mutually exclusive choices. `model` is [{ text, value, tip }].
Rectangle {
    id: root
    property var model: []
    property var current
    property int padding: 14
    property int segmentHeight: 30
    signal picked(var value)

    readonly property int currentIndex: {
        for (let i = 0; i < model.length; ++i)
            if (model[i].value === current) return i
        return -1
    }

    implicitWidth: row.implicitWidth + 6
    implicitHeight: segmentHeight + 6
    radius: Math.min(8, theme.radius)
    color: Qt.alpha(theme.foreground, 0.06)
    border.width: 1
    border.color: Qt.alpha(theme.foreground, 0.08)

    onCurrentIndexChanged: indicator.update()

    Rectangle {
        id: indicator
        // The segment under the indicator; the Repeater makes them after this binding first runs.
        property Item target: null
        function update() { target = root.currentIndex >= 0 ? repeater.itemAt(root.currentIndex) : null }
        visible: target !== null
        x: target ? target.x + row.x : 0
        y: 3
        width: target ? target.width : 0
        height: root.segmentHeight
        radius: Math.max(0, Math.min(6, theme.radius))
        color: theme.accent
        Behavior on x { NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }
        Behavior on width { NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }
    }

    Row {
        id: row
        x: 3
        y: 3
        spacing: 0
        Repeater {
            id: repeater
            model: root.model
            onItemAdded: indicator.update()
            delegate: Item {
                id: seg
                required property var modelData
                required property int index
                readonly property bool on: index === root.currentIndex
                width: label.implicitWidth + root.padding * 2
                height: root.segmentHeight

                Rectangle {
                    anchors.fill: parent
                    radius: Math.max(0, Math.min(6, theme.radius))
                    color: Qt.alpha(theme.foreground, hover.hovered && !seg.on ? 0.08 : 0)
                    Behavior on color { ColorAnimation { duration: 120 } }
                }
                Label {
                    id: label
                    anchors.centerIn: parent
                    text: seg.modelData.text
                    font.pixelSize: 13
                    font.weight: seg.on ? Font.DemiBold : Font.Medium
                    color: seg.on ? theme.accentForeground : Qt.alpha(theme.foreground, 0.8)
                    Behavior on color { ColorAnimation { duration: 140 } }
                }
                HoverHandler { id: hover }
                TapHandler { onTapped: root.picked(seg.modelData.value) }
                ToolTip.visible: hover.hovered && (seg.modelData.tip || "") !== ""
                ToolTip.delay: 500
                ToolTip.text: seg.modelData.tip || ""
            }
        }
    }
}
