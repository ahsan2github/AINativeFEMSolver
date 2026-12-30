import QtQuick
import QtQuick.Controls

// Modern two-option pill toggle ("On" / "Off") keeping accessible AbstractButton labels for tests and keyboard use.
Rectangle {
    id: root

    property bool value: false
    property string accessiblePrefix: ""

    signal toggledValue(bool newValue)

    implicitWidth: row.implicitWidth + 6
    implicitHeight: 32
    radius: Theme.radiusSmall + 2
    color: Theme.strip
    border.width: 1
    border.color: Theme.line

    Row {
        id: row
        anchors.centerIn: parent
        spacing: 3

        AbstractButton {
            id: onButton
            text: qsTr("On")
            implicitWidth: 56
            implicitHeight: 26
            hoverEnabled: true
            Accessible.name: root.accessiblePrefix !== "" ? root.accessiblePrefix + " " + text : text
            onClicked: {
                root.value = true;
                root.toggledValue(true);
            }

            contentItem: Text {
                text: onButton.text
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                font.pixelSize: Theme.small
                font.weight: root.value ? Font.DemiBold : Font.Medium
                color: root.value ? Theme.highlightedText : (onButton.hovered ? Theme.text : Theme.dim)
            }
            background: Rectangle {
                radius: Theme.radiusSmall
                color: root.value ? Theme.highlight : (onButton.hovered ? Theme.hover : "transparent")
                border.width: onButton.visualFocus ? 1.5 : 0
                border.color: Theme.accent
                Behavior on color { ColorAnimation { duration: 110 } }
            }
        }

        AbstractButton {
            id: offButton
            text: qsTr("Off")
            implicitWidth: 56
            implicitHeight: 26
            hoverEnabled: true
            Accessible.name: root.accessiblePrefix !== "" ? root.accessiblePrefix + " " + text : text
            onClicked: {
                root.value = false;
                root.toggledValue(false);
            }

            contentItem: Text {
                text: offButton.text
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                font.pixelSize: Theme.small
                font.weight: !root.value ? Font.DemiBold : Font.Medium
                color: !root.value ? Theme.text : (offButton.hovered ? Theme.text : Theme.dim)
            }
            background: Rectangle {
                radius: Theme.radiusSmall
                color: !root.value ? Theme.surface : (offButton.hovered ? Theme.hover : "transparent")
                border.width: offButton.visualFocus ? 1.5 : (!root.value ? 1 : 0)
                border.color: offButton.visualFocus ? Theme.accent : Theme.lineStrong
                Behavior on color { ColorAnimation { duration: 110 } }
            }
        }
    }
}
