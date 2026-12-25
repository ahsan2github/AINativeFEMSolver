import QtQuick
import QtQuick.Controls

// Stays visible as long as there is something to scroll. The one of the style fades out when it is not used.
ScrollBar {
    id: root

    policy: size < 1 ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
    minimumSize: 0.08
    padding: 2

    contentItem: Rectangle {
        implicitWidth: 8
        implicitHeight: 8
        radius: 4
        color: root.pressed ? Theme.highlight : root.hovered ? Theme.dim : Theme.disabled
    }
    background: Rectangle {
        color: Theme.strip
    }
}
