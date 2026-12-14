import QtQuick
import QtQuick.Shapes

// A tiny sketch of a filter type's response (24 x 14 design box).
Item {
    id: root
    property int filter: 1
    property color color: theme.foreground
    implicitWidth: 24
    implicitHeight: 14

    function pathFor(f) {
        switch (f) {
        case 0x80: return "M1 3 L7 3 C12 3 12 11 17 11 L23 11"
        case 0x40: return "M1 11 L7 11 C12 11 12 3 17 3 L23 3"
        case 4: return "M1 4 L11 4 C16 4 16 11 23 11"
        case 8: return "M1 11 C6 11 8 3 12 3 C16 3 18 11 23 11"
        case 0x10: return "M1 3 C11 3 13 11 23 11"
        default: return "M1 10 L6 10 C10 10 9 3 12 3 C15 3 14 10 18 10 L23 10"
        }
    }

    Shape {
        width: 24
        height: 14
        anchors.centerIn: parent
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            strokeColor: root.color
            strokeWidth: 1.6
            fillColor: "transparent"
            capStyle: ShapePath.RoundCap
            joinStyle: ShapePath.RoundJoin
            PathSvg { path: root.pathFor(root.filter) }
        }
    }
}
