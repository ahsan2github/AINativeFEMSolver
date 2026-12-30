pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls

// The messages of the user, the answers of the assistant and its tool calls.
ListView {
    id: root

    required property ChatViewModel chat
    required property bool ready
    required property int fontSize
    // Follow the newest text unless the user has scrolled up.
    property bool follow: true

    signal fontZoomRequested(int delta)

    clip: true
    spacing: 8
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
        width: ListView.view.width - 20
        fontSize: root.fontSize
    }

    Text {
        anchors.centerIn: parent
        width: Math.min(parent.width - 40, 620)
        visible: root.count === 0
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.WordWrap
        color: Theme.dim
        font.pixelSize: root.fontSize
        text: root.ready
              ? qsTr("Describe an analysis, for example:\n\n\"A 100 x 10 x 10 mm steel bar with k = 50 W/(m K). The left end is at 400 K and the right end at 300 K. How much heat flows through it?\"")
              : qsTr("Load a language model to run analyses from the chat.")
    }
}
