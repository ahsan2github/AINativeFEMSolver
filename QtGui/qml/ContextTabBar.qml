pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls

// The commands of the current menu, in groups separated by a thin divider. Wraps to a second row in a narrow window.
Rectangle {
    id: root

    required property CommandsViewModel commands

    visible: commands.menuOpen
    implicitHeight: visible ? flow.implicitHeight + 12 : 0
    color: Theme.strip

    Flow {
        id: flow
        x: 8
        y: 6
        width: parent.width - 16
        spacing: 15

        Repeater {
            model: root.commands.groups

            Item {
                id: group

                required property int index
                required property var modelData

                implicitWidth: buttons.implicitWidth
                implicitHeight: buttons.implicitHeight

                Rectangle {
                    visible: group.index > 0 && group.x > 0
                    x: -8
                    anchors.verticalCenter: parent.verticalCenter
                    width: 1
                    height: Math.max(14, parent.height - 8)
                    color: Theme.line
                }

                Row {
                    id: buttons
                    spacing: 4

                    Repeater {
                        model: group.modelData.commands

                        AbstractButton {
                            id: tab

                            required property int index
                            required property var modelData
                            readonly property bool current: root.commands.currentCommand === text
                            readonly property bool depressed: down && enabled

                            enabled: !modelData.planned
                            text: modelData.label
                            leftPadding: 12
                            rightPadding: 12
                            topPadding: depressed ? 8 : 6
                            bottomPadding: depressed ? 6 : 8
                            ToolTip.visible: hovered && (modelData.tooltip ?? "") !== ""
                            ToolTip.delay: 400
                            ToolTip.text: modelData.tooltip ?? ""
                            onClicked: root.commands.selectCommand(group.index, index)

                            contentItem: Text {
                                text: tab.text
                                color: !tab.enabled ? Theme.disabled : tab.current ? Theme.highlightedText : Theme.text
                                font.pixelSize: Theme.normal
                                font.bold: tab.current
                            }
                            background: ButtonChrome {
                                active: tab.current
                                hovered: tab.hovered
                                pressed: tab.down
                                focused: tab.visualFocus
                                enabledState: tab.enabled
                                radius: 5
                            }
                        }
                    }
                }
            }
        }
    }
}
