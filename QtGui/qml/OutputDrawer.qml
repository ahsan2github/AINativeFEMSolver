pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls

// Output drawer: Conversation and Run results, smoothly unrolling upward from the chat bar.
Item {
    id: root

    required property ChatViewModel chat
    required property CommandsViewModel commands
    required property SettingsViewModel settings
    required property real fullHeight
    readonly property color panelColor: Theme.panel
    property bool open: false
    property int page: OutputDrawer.Chat
    property real unrolled: open ? 1 : 0        // animated so resizing the window is not

    enum Page { Chat, Results }

    function show(newPage: int) {
        root.page = newPage;
        root.open = true;
    }
    function followChat() {
        conversation.follow = true;
        root.show(OutputDrawer.Chat);
    }

    height: Math.round(fullHeight * unrolled)
    visible: height > 0
    clip: true

    Behavior on unrolled {
        NumberAnimation { duration: 320; easing.type: Easing.InOutCubic }
    }

    Rectangle {
        width: parent.width
        height: root.fullHeight
        color: root.panelColor

        // Clicks and wheel events must not pass through to the 3D viewport underneath.
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.AllButtons
            hoverEnabled: true
            onWheel: wheel => wheel.accepted = true
        }

        Rectangle {
            id: edge
            width: parent.width
            height: 1
            color: Theme.lineStrong
        }

        Item {
            id: header
            anchors.top: edge.bottom
            width: parent.width
            height: 42

            // Segmented pill tab switcher
            Rectangle {
                id: tabTrack
                x: 12
                anchors.verticalCenter: parent.verticalCenter
                radius: Theme.radiusMedium
                color: Theme.strip
                border.width: 1
                border.color: Theme.line
                implicitWidth: tabs.implicitWidth + 6
                implicitHeight: tabs.implicitHeight + 6

                Row {
                    id: tabs
                    anchors.centerIn: parent
                    spacing: 2

                    Repeater {
                        model: [qsTr("Conversation"), qsTr("Run results")]

                        AbstractButton {
                            id: tab

                            required property int index
                            required property string modelData
                            readonly property bool current: root.page === index

                            text: modelData
                            leftPadding: 12
                            rightPadding: 12
                            topPadding: 4
                            bottomPadding: 4
                            hoverEnabled: true
                            onClicked: root.page = index

                            contentItem: Text {
                                text: tab.text
                                color: tab.current ? Theme.text : (tab.hovered ? Theme.text : Theme.dim)
                                font.pixelSize: Theme.small
                                font.weight: tab.current ? Font.DemiBold : Font.Medium
                            }

                            background: Rectangle {
                                radius: Theme.radiusSmall
                                color: tab.current ? Theme.surface
                                     : (tab.hovered || tab.visualFocus) ? Theme.hover : "transparent"
                                border.width: tab.visualFocus ? 1.5 : (tab.current ? 1 : 0)
                                border.color: tab.visualFocus ? Theme.accent : Theme.lineStrong
                                Behavior on color { ColorAnimation { duration: 100 } }
                            }
                        }
                    }
                }
            }

            ArrowButton {
                anchors.centerIn: parent
                pointsDown: true
                text: qsTr("Hide output")
                onClicked: root.open = false
            }

            // Active model chip
            Rectangle {
                visible: root.settings.llmState === SettingsViewModel.Ready && root.settings.modelName !== ""
                anchors.right: actions.left
                anchors.rightMargin: 10
                anchors.verticalCenter: parent.verticalCenter
                radius: Theme.radiusPill
                color: Theme.strip
                border.width: 1
                border.color: Theme.line
                implicitWidth: Math.min(modelChipText.implicitWidth + 16, Math.max(0, parent.width / 2 - actions.width - 70))
                implicitHeight: 24

                Text {
                    id: modelChipText
                    anchors.centerIn: parent
                    width: parent.width - 14
                    horizontalAlignment: Text.AlignHCenter
                    elide: Text.ElideMiddle
                    color: Theme.dim
                    font.pixelSize: Theme.micro
                    font.weight: Font.Medium
                    text: root.settings.modelName
                }
            }

            Row {
                id: actions
                anchors.right: parent.right
                anchors.rightMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                spacing: 8

                // Compact grouped font-size stepper
                Rectangle {
                    visible: root.page === OutputDrawer.Chat
                    anchors.verticalCenter: parent.verticalCenter
                    radius: Theme.radiusSmall
                    color: Theme.strip
                    border.width: 1
                    border.color: Theme.line
                    implicitWidth: fontRow.implicitWidth + 4
                    implicitHeight: 28

                    Row {
                        id: fontRow
                        anchors.centerIn: parent
                        spacing: 2

                        PushButton {
                            compact: true
                            subtle: true
                            implicitWidth: 30
                            implicitHeight: 24
                            leftPadding: 4
                            rightPadding: 4
                            text: qsTr("A-")
                            enabled: root.settings.chatFontSize > 11
                            ToolTip.visible: hovered
                            ToolTip.delay: 500
                            ToolTip.text: qsTr("Smaller conversation text (Ctrl+Wheel)")
                            onClicked: root.settings.adjustChatFontSize(-1)
                        }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            width: 32
                            horizontalAlignment: Text.AlignHCenter
                            color: Theme.dim
                            font.family: Theme.monoFamily
                            font.pixelSize: Theme.micro
                            text: root.settings.chatFontSize + "px"
                        }
                        PushButton {
                            compact: true
                            subtle: true
                            implicitWidth: 30
                            implicitHeight: 24
                            leftPadding: 4
                            rightPadding: 4
                            text: qsTr("A+")
                            enabled: root.settings.chatFontSize < 24
                            ToolTip.visible: hovered
                            ToolTip.delay: 500
                            ToolTip.text: qsTr("Larger conversation text (Ctrl+Wheel)")
                            onClicked: root.settings.adjustChatFontSize(1)
                        }
                    }
                }

                PushButton {
                    id: newChat
                    compact: true
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("New chat")
                    enabled: conversation.count > 0
                    onClicked: root.chat.clear()
                }
            }

            Rectangle {
                anchors.bottom: parent.bottom
                width: parent.width
                height: 1
                color: Theme.line
            }
        }

        Item {
            anchors.top: header.bottom
            anchors.bottom: parent.bottom
            width: parent.width

            Conversation {
                id: conversation
                anchors.fill: parent
                anchors.leftMargin: 16
                anchors.rightMargin: 16
                anchors.topMargin: 12
                anchors.bottomMargin: 12
                visible: root.page === OutputDrawer.Chat
                chat: root.chat
                ready: root.settings.llmState === SettingsViewModel.Ready
                fontSize: root.settings.chatFontSize
                onFontZoomRequested: delta => root.settings.adjustChatFontSize(delta)
            }
            ResultsPane {
                anchors.fill: parent
                visible: root.page === OutputDrawer.Results
                commands: root.commands
            }
        }
    }
}
