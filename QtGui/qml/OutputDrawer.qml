pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls

// All output: the conversation and the results of every run. Unrolls upwards from the chat box, which it sits on.
Item {
    id: root

    required property ChatViewModel chat
    required property CommandsViewModel commands
    required property SettingsViewModel settings
    required property real fullHeight
    property bool open: false
    property int page: OutputDrawer.Chat
    property real unrolled: open ? 1 : 0        // animated, so that resizing the window is not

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
        NumberAnimation { duration: 800; easing.type: Easing.InOutCubic }
    }

    Rectangle {
        width: parent.width
        height: root.fullHeight
        color: Theme.panel

        // Clicks and the wheel must not reach the part view underneath.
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
            color: Theme.line
        }

        Item {
            id: header
            anchors.top: edge.bottom
            width: parent.width
            height: 36

            Row {
                id: tabs
                x: 10
                anchors.verticalCenter: parent.verticalCenter
                spacing: 4

                Repeater {
                    model: [qsTr("Conversation"), qsTr("Run results")]

                    AbstractButton {
                        id: tab

                        required property int index
                        required property string modelData
                        readonly property bool current: root.page === index
                        readonly property bool depressed: down && enabled

                        text: modelData
                        leftPadding: 11
                        rightPadding: 11
                        topPadding: depressed ? 6 : 4
                        bottomPadding: depressed ? 4 : 6
                        onClicked: root.page = index

                        contentItem: Text {
                            text: tab.text
                            color: tab.current ? Theme.highlightedText : Theme.dim
                            font.pixelSize: Theme.normal
                            font.bold: tab.current
                        }
                        background: Item {
                            ButtonChrome {
                                anchors.fill: parent
                                visible: tab.current
                                active: true
                                hovered: tab.hovered
                                pressed: tab.down
                                focused: tab.visualFocus
                                radius: 5
                            }
                            Rectangle {
                                anchors.fill: parent
                                visible: !tab.current && (tab.hovered || tab.visualFocus)
                                radius: 5
                                color: Theme.strip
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
            Text {
                anchors.right: actions.left
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                width: Math.max(0, parent.width / 2 - actions.width - 60)
                horizontalAlignment: Text.AlignRight
                elide: Text.ElideMiddle
                color: Theme.dim
                font.pixelSize: Theme.small
                text: root.settings.llmState === SettingsViewModel.Ready ? root.settings.modelName : ""
            }
            Row {
                id: actions
                anchors.right: parent.right
                anchors.rightMargin: 10
                anchors.verticalCenter: parent.verticalCenter
                spacing: 6

                Row {
                    visible: root.page === OutputDrawer.Chat
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 4

                    PushButton {
                        width: 34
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
                        font.pixelSize: Theme.small
                        text: root.settings.chatFontSize + "px"
                    }
                    PushButton {
                        width: 34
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
                PushButton {
                    id: newChat
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("New chat")
                    enabled: conversation.count > 0
                    onClicked: root.chat.clear()
                }
            }
        }

        Item {
            anchors.top: header.bottom
            anchors.bottom: parent.bottom
            width: parent.width

            Conversation {
                id: conversation
                anchors.fill: parent
                anchors.margins: 10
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
