import QtQuick
import QtQuick.Controls

// Sleek centered pill handle with a crisp chevron that unrolls or collapses the output drawer.
AbstractButton {
    id: root

    property bool pointsDown: false

    implicitWidth: 56
    implicitHeight: 20
    hoverEnabled: true
    Accessible.name: text
    ToolTip.visible: hovered && enabled
    ToolTip.delay: 600
    ToolTip.text: text

    background: Rectangle {
        radius: Theme.radiusPill
        color: root.down ? Theme.pressed
             : (root.hovered || root.visualFocus) ? Theme.accentSoft
             : Theme.surface
        border.width: root.visualFocus ? 1.5 : 1
        border.color: (root.hovered || root.visualFocus) ? Theme.accentBorder : Theme.line

        Behavior on color { ColorAnimation { duration: 110 } }
        Behavior on border.color { ColorAnimation { duration: 110 } }
    }

    contentItem: Item {
        IconGlyph {
            anchors.centerIn: parent
            width: 14
            height: 14
            name: root.pointsDown ? "chevron-down" : "chevron-up"
            color: root.hovered || root.visualFocus ? Theme.arrowHovered : Theme.arrow
            strokeWidth: 1.9
        }
    }
}
