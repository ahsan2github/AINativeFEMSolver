pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls

// The top menu bar. Clicking a menu toggles its child tab bar below it.
Rectangle {
    id: root

    required property CommandsViewModel commands

    implicitHeight: 38
    color: Theme.panel

    Row {
        anchors.fill: parent
        anchors.leftMargin: 6

        Repeater {
            model: root.commands.menus

            AbstractButton {
                id: button

                required property int index
                required property string modelData
                readonly property bool current: root.commands.menuOpen && root.commands.currentMenu === index

                height: parent.height
                leftPadding: 14
                rightPadding: 14
                text: modelData
                onClicked: root.commands.toggleMenu(index)

                contentItem: Text {
                    text: button.text
                    color: button.current ? Theme.accent : Theme.text
                    font.pixelSize: 14
                    font.bold: button.current
                    verticalAlignment: Text.AlignVCenter
                }
                background: Rectangle {
                    color: button.current ? Theme.strip : button.hovered || button.visualFocus ? Theme.raised : "transparent"
                    Rectangle {
                        visible: button.current
                        width: parent.width
                        height: 2
                        color: Theme.accent
                    }
                }
            }
        }
    }

    Rectangle {
        visible: !root.commands.menuOpen
        anchors.bottom: parent.bottom
        width: parent.width
        height: 1
        color: Theme.line
    }
}
