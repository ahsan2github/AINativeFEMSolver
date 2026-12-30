import QtQuick
import QtQuick.Controls

// Tactile 3D push button matching the workbench theme (supports highlighted, checkable, and flat states).
Button {
    id: root

    readonly property bool isPrimary: highlighted || (checkable && checked)
    readonly property bool isDepressed: down && enabled

    leftPadding: 13
    rightPadding: 13
    topPadding: isDepressed ? 8 : 6
    bottomPadding: isDepressed ? 6 : 8

    contentItem: Text {
        text: root.text
        font.family: root.font.family
        font.pixelSize: root.font.pixelSize
        font.bold: root.isPrimary
        color: !root.enabled ? Theme.disabled
             : root.isPrimary ? Theme.highlightedText
             : root.flat ? Theme.accent : Theme.text
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }

    background: Item {
        implicitWidth: 64
        implicitHeight: 30

        ButtonChrome {
            anchors.fill: parent
            visible: !root.flat
            active: root.isPrimary
            hovered: root.hovered
            pressed: root.down
            focused: root.visualFocus
            enabledState: root.enabled
            radius: 6
        }

        Rectangle {
            anchors.fill: parent
            visible: root.flat && (root.hovered || root.visualFocus)
            radius: 5
            color: Theme.raised
        }
    }
}
