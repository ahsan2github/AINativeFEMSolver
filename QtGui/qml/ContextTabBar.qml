pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls

// The commands of the current menu, in groups. Wraps to a second row in a narrow window.
Rectangle {
    id: root

    required property CommandsViewModel commands

    implicitHeight: flow.implicitHeight + 12
    color: Theme.strip

    Flow {
        id: flow
        x: 8
        y: 6
        width: parent.width - 16
        spacing: 6

        Repeater {
            model: root.commands.groups

            Row {
                id: group

                required property int index
                required property var modelData

                spacing: 2

                Text {
                    visible: text !== ""
                    height: parent.height
                    leftPadding: group.index > 0 ? 8 : 4
                    rightPadding: 4
                    text: group.modelData.label
                    color: Theme.dim
                    font.pixelSize: Theme.small
                    verticalAlignment: Text.AlignVCenter
                }

                Repeater {
                    model: group.modelData.commands

                    AbstractButton {
                        id: tab

                        required property int index
                        required property var modelData
                        readonly property bool current: root.commands.currentCommand === text

                        enabled: !modelData.planned
                        text: modelData.label
                        padding: 7
                        leftPadding: 11
                        rightPadding: 11
                        onClicked: root.commands.selectCommand(group.index, index)

                        contentItem: Text {
                            text: tab.text
                            color: !tab.enabled ? Theme.disabled : tab.current ? Theme.highlightedText : Theme.text
                            font.pixelSize: Theme.normal
                        }
                        background: Rectangle {
                            radius: 4
                            color: tab.current ? Theme.highlight : tab.hovered || tab.visualFocus ? Theme.line : Theme.raised
                            opacity: tab.enabled ? 1 : 0.5
                        }
                    }
                }
            }
        }
    }
}
