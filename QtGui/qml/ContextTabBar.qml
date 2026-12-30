pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls

// Structured command ribbon: commands grouped under subtle uppercase category captions, wrapping cleanly on narrow windows.
Rectangle {
    id: root

    required property CommandsViewModel commands

    visible: commands.menuOpen
    implicitHeight: visible ? flow.implicitHeight + 16 : 0
    color: Theme.strip

    Flow {
        id: flow
        x: 12
        y: 8
        width: parent.width - 24
        spacing: 16

        Repeater {
            model: root.commands.groups

            Item {
                id: group

                required property int index
                required property var modelData
                readonly property string groupLabel: group.modelData.label ?? ""

                implicitWidth: Math.max(buttons.implicitWidth, groupCaption.visible ? groupCaption.implicitWidth : 0)
                implicitHeight: groupCol.implicitHeight

                Rectangle {
                    visible: group.index > 0 && group.x > 0
                    x: -8
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    anchors.topMargin: 2
                    anchors.bottomMargin: 2
                    width: 1
                    color: Theme.line
                }

                Column {
                    id: groupCol
                    spacing: 4

                    Text {
                        id: groupCaption
                        visible: group.groupLabel !== ""
                        text: group.groupLabel.toUpperCase()
                        color: Theme.dim
                        font.pixelSize: 10
                        font.weight: Font.DemiBold
                        font.letterSpacing: 0.7
                        leftPadding: 2
                    }

                    Row {
                        id: buttons
                        spacing: 5

                        Repeater {
                            model: group.modelData.commands

                            AbstractButton {
                                id: tab

                                required property int index
                                required property var modelData
                                readonly property bool current: root.commands.currentCommand === text

                                enabled: !modelData.planned
                                text: modelData.label
                                leftPadding: 11
                                rightPadding: 11
                                topPadding: 5
                                bottomPadding: 5
                                hoverEnabled: true
                                ToolTip.visible: hovered && (modelData.tooltip ?? "") !== ""
                                ToolTip.delay: 400
                                ToolTip.text: modelData.tooltip ?? ""
                                onClicked: root.commands.selectCommand(group.index, index)

                                contentItem: Text {
                                    text: tab.text
                                    color: !tab.enabled ? Theme.disabled
                                         : tab.current ? Theme.highlightedText
                                         : Theme.text
                                    font.pixelSize: Theme.small
                                    font.weight: tab.current ? Font.DemiBold : Font.Medium
                                    verticalAlignment: Text.AlignVCenter
                                }

                                background: ButtonChrome {
                                    active: tab.current
                                    hovered: tab.hovered
                                    pressed: tab.down
                                    focused: tab.visualFocus
                                    enabledState: tab.enabled
                                    radius: Theme.radiusSmall
                                }
                            }
                        }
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
