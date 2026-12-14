import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

// A thin slider in the theme's colors. It never takes the keyboard focus, so
// the arrow keys stay with the window's shortcuts.
Slider {
    id: control
    focusPolicy: Qt.NoFocus
    implicitHeight: 24
    implicitWidth: 120
    Material.accent: theme.accent

    background: Item {
        x: control.leftPadding
        y: control.topPadding + control.availableHeight / 2 - height / 2
        width: control.availableWidth
        height: 24

        Rectangle {
            id: track
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width
            height: 4
            radius: 2
            color: Qt.alpha(theme.foreground, 0.14)

            Rectangle {
                // Fills from the left, or outward from the middle for a
                // slider with a center (gain).
                property real mid: control.center ? 0.5 : 0
                x: Math.min(control.visualPosition, mid) * parent.width
                width: Math.abs(control.visualPosition - mid) * parent.width
                height: parent.height
                radius: 2
                color: theme.accent
            }
        }
    }

    handle: Rectangle {
        x: control.leftPadding + control.visualPosition * (control.availableWidth - width)
        y: control.topPadding + control.availableHeight / 2 - height / 2
        width: 16
        height: 16
        radius: 8
        color: theme.accent
        border.width: 3
        border.color: theme.background
        scale: control.pressed ? 1.2 : control.hovered ? 1.1 : 1
        Behavior on scale { NumberAnimation { duration: 120; easing.type: Easing.OutCubic } }
    }

    // Draws the fill from the middle (for a bipolar value such as gain).
    property bool center: false
}
