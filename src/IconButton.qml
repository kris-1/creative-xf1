import QtQuick
import QtQuick.Controls

// A square, flat button for an icon, with a hover and checked state and a
// tooltip. It never takes the keyboard focus.
AbstractButton {
    id: control
    property string tip: ""
    property int size: 36
    focusPolicy: Qt.NoFocus
    implicitWidth: size
    implicitHeight: size
    hoverEnabled: true

    background: Rectangle {
        radius: Math.min(8, theme.radius)
        color: control.checked ? Qt.alpha(theme.accent, 0.18)
               : Qt.alpha(theme.foreground, control.down ? 0.14 : control.hovered ? 0.09 : 0)
        Behavior on color { ColorAnimation { duration: 120 } }
    }

    ToolTip.visible: hovered && tip !== ""
    ToolTip.delay: 500
    ToolTip.text: tip
}
