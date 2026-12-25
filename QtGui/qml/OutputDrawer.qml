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

                        text: modelData
                        padding: 5
                        leftPadding: 10
                        rightPadding: 10
                        onClicked: root.page = index

                        contentItem: Text {
                            text: tab.text
                            color: tab.current ? Theme.text : Theme.dim
                            font.pixelSize: Theme.normal
                            font.bold: tab.current
                        }
                        background: Rectangle {
                            radius: 4
                            color: tab.current ? Theme.raised : tab.hovered || tab.visualFocus ? Theme.strip : "transparent"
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
                anchors.right: newChat.left
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                width: Math.max(0, parent.width / 2 - newChat.width - 60)
                horizontalAlignment: Text.AlignRight
                elide: Text.ElideMiddle
                color: Theme.dim
                font.pixelSize: Theme.small
                text: root.settings.llmState === SettingsViewModel.Ready ? root.settings.modelName : ""
            }
            Button {
                id: newChat
                anchors.right: parent.right
                anchors.rightMargin: 10
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("New chat")
                enabled: conversation.count > 0
                flat: true
                onClicked: root.chat.clear()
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
            }
            ResultsPane {
                anchors.fill: parent
                visible: root.page === OutputDrawer.Results
                commands: root.commands
            }
        }
    }
}
