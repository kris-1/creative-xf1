import QtQuick
import QtQuick.Shapes

// A speaker drawn with paths (24 x 24 design box), scaled to `size`.
// `level` 0 = crossed out, 1 = one wave, 2 = two waves.
Item {
    id: root
    property color color: theme.foreground
    property real size: 20
    property int level: 2
    property bool slashed: level === 0
    implicitWidth: size
    implicitHeight: size

    Shape {
        width: 24
        height: 24
        anchors.centerIn: parent
        scale: root.size / 24
        preferredRendererType: Shape.CurveRenderer

        ShapePath {
            fillColor: root.color
            strokeColor: "transparent"
            PathSvg { path: "M3 9.5 L7.2 9.5 L12.5 5 L12.5 19 L7.2 14.5 L3 14.5 Z" }
        }
        ShapePath {
            strokeColor: root.color
            strokeWidth: 1.9
            fillColor: "transparent"
            capStyle: ShapePath.RoundCap
            PathSvg { path: root.level >= 1 ? "M15.8 9.2 C17.2 10.6 17.2 13.4 15.8 14.8" : "" }
        }
        ShapePath {
            strokeColor: root.color
            strokeWidth: 1.9
            fillColor: "transparent"
            capStyle: ShapePath.RoundCap
            PathSvg { path: root.level >= 2 ? "M18.4 6.4 C21.3 9.3 21.3 14.7 18.4 17.6" : "" }
        }
        ShapePath {
            strokeColor: root.slashed ? root.color : "transparent"
            strokeWidth: 1.9
            fillColor: "transparent"
            capStyle: ShapePath.RoundCap
            PathSvg { path: "M16 9.5 L21.5 15 M21.5 9.5 L16 15" }
        }
    }
}
