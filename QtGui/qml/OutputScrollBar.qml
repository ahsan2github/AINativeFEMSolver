import QtQuick
import QtQuick.Controls

// Slim, modern scrollbar that stays visible while scrollable so overflow is always discoverable.
ScrollBar {
    id: root

    policy: size < 1 ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
    minimumSize: 0.08
    padding: 3
    hoverEnabled: true

    contentItem: Rectangle {
        implicitWidth: 6
        implicitHeight: 6
        radius: 3
        color: root.pressed ? Theme.accent : root.hovered ? Theme.dim : Theme.lineStrong
        Behavior on color { ColorAnimation { duration: 100 } }
    }
    background: Rectangle {
        color: "transparent"
    }
}
