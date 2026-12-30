import QtQuick
import QtQuick.Shapes

// Crisp procedural vector icons rendered cleanly at any DPI without external bitmap assets.
Item {
    id: root

    property string name: ""
    property color color: Theme.text
    property real strokeWidth: 1.6

    implicitWidth: 16
    implicitHeight: 16

    function pathData(iconName: string): string {
        switch (iconName) {
        case "close":
            return "M 4 4 L 12 12 M 12 4 L 4 12";
        case "chevron-up":
            return "M 3.5 10.2 L 8 5.7 L 12.5 10.2";
        case "chevron-down":
            return "M 3.5 5.8 L 8 10.3 L 12.5 5.8";
        case "chevron-right":
            return "M 5.8 3.5 L 10.3 8 L 5.8 12.5";
        case "chevron-left":
            return "M 10.2 3.5 L 5.7 8 L 10.2 12.5";
        case "mesh":
            return "M 2.5 2.5 L 13.5 2.5 L 13.5 13.5 L 2.5 13.5 Z M 8 2.5 L 8 13.5 M 2.5 8 L 13.5 8 M 2.5 2.5 L 13.5 13.5";
        case "fit":
            return "M 2.5 6 L 2.5 2.5 L 6 2.5 M 10 2.5 L 13.5 2.5 L 13.5 6 M 13.5 10 L 13.5 13.5 L 10 13.5 M 6 13.5 L 2.5 13.5 L 2.5 10";
        case "reset":
            return "M 8 2 L 13.2 5 L 13.2 11 L 8 14 L 2.8 11 L 2.8 5 Z M 8 8 L 8 14 M 8 8 L 13.2 5 M 8 8 L 2.8 5";
        case "cube":
            return "M 8 1.8 L 13.6 5 L 13.6 11 L 8 14.2 L 2.4 11 L 2.4 5 Z M 8 8.2 L 8 14.2 M 8 8.2 L 13.6 5 M 8 8.2 L 2.4 5";
        case "folder":
            return "M 2 4.5 C 2 3.7 2.7 3 3.5 3 L 6.3 3 L 7.8 4.8 L 12.5 4.8 C 13.3 4.8 14 5.5 14 6.3 L 14 11.5 C 14 12.3 13.3 13 12.5 13 L 3.5 13 C 2.7 13 2 12.3 2 11.5 Z";
        case "send":
            return "M 8 12.8 L 8 3.4 M 4 7.2 L 8 3.2 L 12 7.2";
        case "stop":
            return "M 4.2 4.2 L 11.8 4.2 L 11.8 11.8 L 4.2 11.8 Z";
        case "check":
            return "M 3.2 8.4 L 6.4 11.6 L 12.8 4.8";
        case "plus":
            return "M 8 3.5 L 8 12.5 M 3.5 8 L 12.5 8";
        case "minus":
            return "M 3.5 8 L 12.5 8";
        case "sparkle":
            return "M 8 2 L 9.5 6.5 L 14 8 L 9.5 9.5 L 8 14 L 6.5 9.5 L 2 8 L 6.5 6.5 Z";
        default:
            return "";
        }
    }

    Shape {
        anchors.centerIn: parent
        width: 16
        height: 16
        scale: Math.min(root.width / 16, root.height / 16)
        preferredRendererType: Shape.CurveRenderer

        ShapePath {
            fillColor: root.name === "stop" ? root.color : "transparent"
            strokeColor: root.color
            strokeWidth: root.strokeWidth
            capStyle: ShapePath.RoundCap
            joinStyle: ShapePath.RoundJoin

            PathSvg {
                path: root.pathData(root.name)
            }
        }
    }
}
