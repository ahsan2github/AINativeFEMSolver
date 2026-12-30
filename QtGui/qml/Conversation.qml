pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls

// The conversation stream: user messages, assistant answers, and collapsible tool calls.
ListView {
    id: root

    required property ChatViewModel chat
    required property bool ready
    required property int fontSize
    // Follow the newest text unless the user has scrolled up.
    property bool follow: true

    signal fontZoomRequested(int delta)

    clip: true
    spacing: 12
    model: root.chat
    boundsBehavior: Flickable.StopAtBounds
    onMovementEnded: follow = atYEnd
    onContentHeightChanged: if (follow) Qt.callLater(positionViewAtEnd)
    onVisibleChanged: if (visible && follow) Qt.callLater(positionViewAtEnd)
    ScrollBar.vertical: OutputScrollBar {
        onPressedChanged: if (!pressed) root.follow = root.atYEnd
    }

    WheelHandler {
        acceptedModifiers: Qt.ControlModifier
        onWheel: event => {
            if (event.angleDelta.y !== 0)
                root.fontZoomRequested(event.angleDelta.y > 0 ? 1 : -1);
        }
    }

    delegate: ChatMessage {
        width: Math.max(0, ListView.view.width - 16)
        fontSize: root.fontSize
    }

    // Welcoming empty-conversation card
    Rectangle {
        anchors.centerIn: parent
        width: Math.min(parent.width - 32, 560)
        implicitHeight: emptyCol.implicitHeight + 36
        visible: root.count === 0
        radius: Theme.radiusLarge
        color: Theme.surface
        border.width: 1
        border.color: Theme.line

        Column {
            id: emptyCol
            anchors.centerIn: parent
            width: parent.width - 40
            spacing: 10

            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 8

                IconGlyph {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 16
                    height: 16
                    name: "sparkle"
                    color: Theme.accent
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Thermal Analysis Assistant")
                    color: Theme.text
                    font.pixelSize: Theme.subheading
                    font.weight: Font.DemiBold
                }
            }

            Text {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                color: Theme.dim
                font.pixelSize: Theme.small
                text: root.ready
                    ? qsTr("Describe your geometry, materials, boundary conditions, and what you want to compute.")
                    : qsTr("Load a language model in Settings or from the bar below to run analyses from the chat.")
            }

            Rectangle {
                visible: root.ready
                width: parent.width
                implicitHeight: exampleText.implicitHeight + 20
                radius: Theme.radiusMedium
                color: Theme.strip
                border.width: 1
                border.color: Theme.line

                Text {
                    id: exampleText
                    anchors.fill: parent
                    anchors.margins: 10
                    wrapMode: Text.WordWrap
                    lineHeight: 1.35
                    color: Theme.text
                    font.pixelSize: Math.max(Theme.small, root.fontSize - 1)
                    text: qsTr("\"A 100 x 10 x 10 mm steel bar with k = 50 W/(m K). The left end is at 400 K and the right end at 300 K. How much heat flows through it?\"")
                }
            }
        }
    }
}
