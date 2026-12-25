import QtQuick
import QtQuick.Controls
import QtQuick.Shapes

// The green arrow that unrolls or collapses the output. The text is for tooltips and screen readers.
AbstractButton {
    id: root

    property bool pointsDown: false

    implicitWidth: 64
    implicitHeight: 24
    Accessible.name: text
    ToolTip.visible: hovered && enabled
    ToolTip.delay: 600
    ToolTip.text: text

    background: Rectangle {
        radius: 4
        color: root.hovered || root.visualFocus ? Theme.line : "transparent"
    }
    contentItem: Item {
        Shape {
            anchors.centerIn: parent
            width: 28
            height: 16
            rotation: root.pointsDown ? 180 : 0
            preferredRendererType: Shape.CurveRenderer

            ShapePath {
                fillColor: root.hovered ? Theme.arrowHovered : Theme.arrow
                strokeWidth: -1
                startX: 14; startY: 0
                PathLine { x: 28; y: 9 }
                PathLine { x: 20; y: 9 }
                PathLine { x: 20; y: 16 }
                PathLine { x: 8; y: 16 }
                PathLine { x: 8; y: 9 }
                PathLine { x: 0; y: 9 }
            }
        }
    }
}
