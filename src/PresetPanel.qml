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
    // The preset whose row asks before deleting. Kept here, by id, because
    // the rows are rebuilt whenever the list changes (a save, a rename).
    property string confirmingId: ""

    function categoryName(c) {
        switch (c) {
        case "Mine": return qsTr("My presets")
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
            shown.append({ pid: p.id, name: p.name, category: p.category, bandCount: p.bandCount, own: p.own })
        }
    }
    onAllChanged: rebuild()
    onQueryChanged: rebuild()
    Component.onCompleted: rebuild()

    // A small line icon for the row actions.
    component Glyph: Canvas {
        id: glyph
        property string kind: "pencil"
        width: 14
        height: 14
        onPaint: {
            const ctx = getContext("2d")
            ctx.clearRect(0, 0, width, height)
            ctx.strokeStyle = Qt.alpha(theme.foreground, 0.75)
            ctx.lineWidth = 1.4
            ctx.lineCap = "round"
            ctx.lineJoin = "round"
            ctx.beginPath()
            if (kind === "pencil") {
                ctx.moveTo(2.5, 11.5); ctx.lineTo(3.3, 8.5); ctx.lineTo(9.3, 2.5)
                ctx.lineTo(11.5, 4.7); ctx.lineTo(5.5, 10.7); ctx.closePath()
                ctx.moveTo(8, 3.8); ctx.lineTo(10.2, 6)
            } else {
                ctx.moveTo(2.5, 4); ctx.lineTo(11.5, 4)
                ctx.moveTo(5.5, 4); ctx.lineTo(5.5, 2.5); ctx.lineTo(8.5, 2.5); ctx.lineTo(8.5, 4)
                ctx.moveTo(3.8, 4); ctx.lineTo(4.4, 11.5); ctx.lineTo(9.6, 11.5); ctx.lineTo(10.2, 4)
            }
            ctx.stroke()
        }
        Connections {
            target: theme
            function onChanged() { glyph.requestPaint() }
        }
    }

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
                required property bool own
                readonly property bool current: pid === backend.presetId
                // Own presets: the name turns into a field, or the row asks
                // before deleting.
                property bool renaming: false
                readonly property bool confirming: root.confirmingId === pid
                readonly property bool showActions: own && !renaming && !confirming && (hover.hovered || current)
                function startRename() {
                    if (confirming) root.confirmingId = ""
                    renaming = true
                    rename.text = name
                    rename.forceActiveFocus()
                    rename.selectAll()
                }
                function endRename(save) {
                    const text = rename.text
                    renaming = false
                    // Hand the keyboard back, or the window's keys stay off.
                    Window.window.contentItem.forceActiveFocus()
                    if (save) backend.renamePreset(pid, text)
                }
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
                    id: nameLabel
                    visible: !row.renaming && !row.confirming
                    anchors.left: parent.left
                    anchors.leftMargin: 14
                    anchors.right: row.showActions ? actions.left : tick.left
                    anchors.rightMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    text: row.name
                    horizontalAlignment: Text.AlignLeft
                    elide: Text.ElideRight
                    font.pixelSize: 14
                    font.weight: row.current ? Font.DemiBold : Font.Normal
                    color: row.current ? theme.accent : theme.foreground
                }
                TextField {
                    id: rename
                    visible: row.renaming
                    anchors.left: parent.left
                    anchors.leftMargin: 8
                    anchors.right: parent.right
                    anchors.rightMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    font.pixelSize: 14
                    selectByMouse: true
                    topPadding: 4
                    bottomPadding: 4
                    leftPadding: 8
                    rightPadding: 8
                    Material.roundedScale: theme.radius
                    background: Rectangle {
                        implicitHeight: 28
                        radius: Math.min(6, theme.radius)
                        color: Qt.alpha(theme.accent, 0.10)
                        border.width: 1
                        border.color: theme.accent
                    }
                    onAccepted: row.endRename(true)
                    Keys.onEscapePressed: row.endRename(false)
                    // Clicking elsewhere abandons the rename.
                    onActiveFocusChanged: if (!activeFocus && row.renaming) row.renaming = false
                }
                // Rename and delete, for own presets.
                Row {
                    id: actions
                    visible: row.showActions
                    anchors.right: tick.visible ? tick.left : parent.right
                    anchors.rightMargin: tick.visible ? 6 : 8
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 2
                    IconButton {
                        objectName: "renamePreset"
                        size: 28
                        tip: qsTr("Rename")
                        onClicked: row.startRename()
                        contentItem: Item { Glyph { anchors.centerIn: parent; kind: "pencil" } }
                    }
                    IconButton {
                        objectName: "deletePreset"
                        size: 28
                        tip: qsTr("Delete")
                        onClicked: root.confirmingId = row.pid
                        contentItem: Item { Glyph { anchors.centerIn: parent; kind: "trash" } }
                    }
                }
                // The inline confirmation.
                RowLayout {
                    visible: row.confirming
                    anchors.fill: parent
                    anchors.leftMargin: 14
                    anchors.rightMargin: 6
                    spacing: 2
                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Delete?")
                        elide: Text.ElideRight
                        font.pixelSize: 14
                    }
                    Button {
                        objectName: "confirmDelete"
                        focusPolicy: Qt.NoFocus
                        flat: true
                        implicitHeight: 30
                        horizontalPadding: 10
                        font.pixelSize: 13
                        Material.roundedScale: theme.radius
                        Material.foreground: theme.colors.red || theme.foreground
                        text: qsTr("Delete")
                        onClicked: { const id = row.pid; root.confirmingId = ""; backend.deletePreset(id) }
                    }
                    Button {
                        objectName: "cancelDelete"
                        focusPolicy: Qt.NoFocus
                        flat: true
                        implicitHeight: 30
                        horizontalPadding: 10
                        font.pixelSize: 13
                        Material.roundedScale: theme.radius
                        text: qsTr("Cancel")
                        onClicked: root.confirmingId = ""
                    }
                }
                // A check mark for the active preset.
                Canvas {
                    id: tick
                    visible: row.current && !row.renaming && !row.confirming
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
                HoverHandler { id: hover; cursorShape: row.renaming ? Qt.IBeamCursor : Qt.PointingHandCursor }
                // Only the name area applies the preset, so the action
                // buttons do not; a double click on an own preset renames it.
                TapHandler {
                    id: tap
                    enabled: !row.renaming && !row.confirming
                    onTapped: if (tap.point.position.x < (row.showActions ? actions.x : tick.x)) backend.applyPreset(row.pid)
                    onDoubleTapped: if (row.own && tap.point.position.x < (row.showActions ? actions.x : tick.x)) row.startRename()
                }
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
