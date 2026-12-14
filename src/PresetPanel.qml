import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// The presets: a search field and the list in sections, the active one marked.
Rectangle {
    id: root
    color: Qt.tint(theme.background, Qt.alpha(theme.foreground, 0.035))
    readonly property alias searchField: search
    readonly property var all: backend.presets
    readonly property string query: search.text.trim().toLowerCase()

    function categoryName(c) {
        switch (c) {
        case "Main": return qsTr("Main")
        case "Music": return qsTr("Music")
        case "Game Genre": return qsTr("Game Genre")
        case "Game Title": return qsTr("Game Title")
        default: return c
        }
    }
    function focusSearch() { search.forceActiveFocus(); search.selectAll() }

    // The list's model is rebuilt on a change of presets or search, so the
    // sections and sticky headers have roles to read.
    ListModel { id: shown }
    function rebuild() {
        shown.clear()
        for (const p of all) {
            if (query !== "" && p.name.toLowerCase().indexOf(query) < 0) continue
            shown.append({ pid: p.id, name: p.name, category: p.category, bandCount: p.bandCount })
        }
    }
    onAllChanged: rebuild()
    onQueryChanged: rebuild()
    Component.onCompleted: rebuild()

    Rectangle {
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        width: 1
        color: Qt.alpha(theme.foreground, 0.08)
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 16
        spacing: 12

        RowLayout {
            Layout.fillWidth: true
            Label {
                text: qsTr("Presets")
                font.pixelSize: 16
                font.weight: Font.DemiBold
            }
            Item { Layout.fillWidth: true }
            Label {
                text: qsTr("%Ln presets", "", root.all.length)
                font.pixelSize: 12
                color: Qt.alpha(theme.foreground, 0.55)
            }
        }

        TextField {
            id: search
            Layout.fillWidth: true
            visible: root.all.length > 0
            // Material would float a placeholder text over the field's border
            // when focused; draw it as a plain hint instead.
            font.pixelSize: 13
            selectByMouse: true
            leftPadding: 12
            rightPadding: 12
            Material.roundedScale: theme.radius
            background: Rectangle {
                implicitHeight: 36
                radius: Math.min(6, theme.radius)
                color: search.activeFocus ? Qt.alpha(theme.accent, 0.10) : Qt.alpha(theme.foreground, 0.06)
                border.width: 1
                border.color: search.activeFocus ? theme.accent : Qt.alpha(theme.foreground, 0.10)
                Behavior on color { ColorAnimation { duration: 120 } }
            }
            Label {
                anchors.fill: parent
                anchors.leftMargin: search.leftPadding
                verticalAlignment: Text.AlignVCenter
                visible: search.text.length === 0
                text: qsTr("Search presets")
                font.pixelSize: 13
                color: Qt.alpha(theme.foreground, 0.45)
            }
            Keys.onEscapePressed: Window.window.contentItem.forceActiveFocus()
            Keys.onReturnPressed: Window.window.contentItem.forceActiveFocus()
        }

        ListView {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: shown.count > 0
            clip: true
            model: shown
            spacing: 2
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

            section.property: "category"
            section.criteria: ViewSection.FullString
            section.labelPositioning: ViewSection.InlineLabels | ViewSection.CurrentLabelAtStart
            section.delegate: Rectangle {
                required property string section
                width: ListView.view.width
                height: 32
                color: root.color
                Label {
                    anchors.left: parent.left
                    anchors.leftMargin: 10
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 4
                    text: root.categoryName(parent.section).toUpperCase()
                    font.pixelSize: 11
                    font.weight: Font.DemiBold
                    font.letterSpacing: 1
                    color: Qt.alpha(theme.foreground, 0.5)
                }
            }

            delegate: Rectangle {
                id: row
                required property string pid
                required property string name
                required property int bandCount
                readonly property bool current: pid === backend.presetId
                width: ListView.view.width
                height: 38
                radius: Math.min(6, theme.radius)
                color: current ? Qt.alpha(theme.accent, 0.16)
                       : Qt.alpha(theme.foreground, tap.pressed ? 0.10 : hover.hovered ? 0.07 : 0)
                Behavior on color { ColorAnimation { duration: 120 } }

                Rectangle {
                    visible: row.current
                    anchors.left: parent.left
                    anchors.verticalCenter: parent.verticalCenter
                    width: 3
                    height: 18
                    radius: 1.5
                    color: theme.accent
                }
                Label {
                    anchors.left: parent.left
                    anchors.leftMargin: 14
                    anchors.right: tick.left
                    anchors.rightMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    text: row.name
                    horizontalAlignment: Text.AlignLeft
                    elide: Text.ElideRight
                    font.pixelSize: 14
                    font.weight: row.current ? Font.DemiBold : Font.Normal
                    color: row.current ? theme.accent : theme.foreground
                }
                // A check mark for the active preset.
                Canvas {
                    id: tick
                    visible: row.current
                    anchors.right: parent.right
                    anchors.rightMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    width: 14
                    height: 14
                    onPaint: {
                        const ctx = getContext("2d")
                        ctx.clearRect(0, 0, width, height)
                        ctx.strokeStyle = theme.accent
                        ctx.lineWidth = 2
                        ctx.lineCap = "round"
                        ctx.lineJoin = "round"
                        ctx.beginPath()
                        ctx.moveTo(2, 7.5)
                        ctx.lineTo(5.8, 11)
                        ctx.lineTo(12, 3.5)
                        ctx.stroke()
                    }
                    Connections {
                        target: theme
                        function onChanged() { tick.requestPaint() }
                    }
                }
                HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
                TapHandler { id: tap; onTapped: backend.applyPreset(row.pid) }
            }
        }

        // Nothing found for the search.
        Label {
            Layout.fillWidth: true
            Layout.topMargin: 12
            visible: root.all.length > 0 && shown.count === 0
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: qsTr("No preset matches “%1”.").arg(search.text.trim())
            color: Qt.alpha(theme.foreground, 0.6)
        }

        // No presets at all: say where they come from.
        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: root.all.length === 0
            visible: root.all.length === 0
            spacing: 10
            Item { Layout.fillHeight: true }
            Label {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                font.pixelSize: 15
                font.weight: Font.DemiBold
                text: qsTr("No presets yet")
            }
            Label {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                color: Qt.alpha(theme.foreground, 0.65)
                text: qsTr("Presets are JSON files. Put them in this folder and they show up here.")
            }
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: path.implicitHeight + 20
                radius: Math.min(6, theme.radius)
                color: Qt.alpha(theme.foreground, 0.06)
                TextEdit {
                    id: path
                    objectName: "presetPath"
                    anchors.fill: parent
                    anchors.margins: 10
                    readOnly: true
                    selectByMouse: true
                    wrapMode: TextEdit.WrapAnywhere
                    text: backend.presetDirectory
                    font.family: "monospace"
                    font.pixelSize: 12
                    color: theme.foreground
                    selectionColor: theme.accent
                    selectedTextColor: theme.accentForeground
                }
            }
            Button {
                Layout.alignment: Qt.AlignHCenter
                focusPolicy: Qt.NoFocus
                flat: true
                Material.roundedScale: theme.radius
                text: qsTr("Reload presets")
                onClicked: backend.reloadPresets()
            }
            Item { Layout.fillHeight: true }
        }
    }
}
