pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls

// Modern top navigation header with subtle brand mark and clean underlined tab states.
Rectangle {
    id: root

    required property CommandsViewModel commands

    implicitHeight: 44
    color: Theme.panel

    Row {
        anchors.fill: parent
        anchors.leftMargin: 12
        anchors.rightMargin: 12
        spacing: 2

        // Compact brand emblem
        Row {
            anchors.verticalCenter: parent.verticalCenter
            spacing: 8
            rightPadding: 10

            Rectangle {
                width: 24
                height: 24
                radius: 6
                anchors.verticalCenter: parent.verticalCenter
                color: Theme.accentSoft
                border.width: 1
                border.color: Theme.accentBorder

                IconGlyph {
                    anchors.centerIn: parent
                    width: 14
                    height: 14
                    name: "cube"
                    color: Theme.accent
                    strokeWidth: 1.7
                }
            }

            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: "FEM3D"
                color: Theme.text
                font.pixelSize: 13
                font.weight: Font.DemiBold
                font.letterSpacing: 0.6
            }
        }

        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            width: 1
            height: 20
            color: Theme.line
        }

        Item { width: 6; height: 1 }

        Repeater {
            model: root.commands.menus

            AbstractButton {
                id: button

                required property int index
                required property string modelData
                readonly property bool current: root.commands.menuOpen && root.commands.currentMenu === index

                height: parent.height
                leftPadding: 12
                rightPadding: 12
                hoverEnabled: true
                text: modelData
                onClicked: root.commands.toggleMenu(index)

                contentItem: Text {
                    text: button.text
                    color: button.current ? Theme.accent : (button.hovered ? Theme.text : Theme.dim)
                    font.pixelSize: Theme.normal
                    font.weight: button.current ? Font.DemiBold : Font.Medium
                    verticalAlignment: Text.AlignVCenter
                    Behavior on color { ColorAnimation { duration: 110 } }
                }

                background: Item {
                    Rectangle {
                        anchors.fill: parent
                        anchors.topMargin: 6
                        anchors.bottomMargin: 6
                        radius: Theme.radiusSmall
                        color: button.current ? Theme.accentSoft
                             : (button.hovered || button.visualFocus) ? Theme.hover
                             : "transparent"
                        border.width: button.visualFocus ? 1 : 0
                        border.color: Theme.accent
                        Behavior on color { ColorAnimation { duration: 110 } }
                    }
                    Rectangle {
                        visible: button.current
                        anchors.bottom: parent.bottom
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: Math.max(18, parent.width - 16)
                        height: 2
                        radius: 1
                        color: Theme.accent
                    }
                }
            }
        }
    }

    Rectangle {
        anchors.bottom: parent.bottom
        width: parent.width
        height: 1
        color: Theme.line
    }
}
