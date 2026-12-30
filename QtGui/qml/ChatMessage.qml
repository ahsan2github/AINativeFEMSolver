import QtQuick
import QtQuick.Controls

// One entry of the conversation. A tool call shows its arguments and result when clicked.
Item {
    id: root

    required property int kind
    required property string text
    required property string detail
    required property bool finished
    required property bool failed
    readonly property bool isTool: kind === ChatViewModel.Tool
    readonly property bool isUser: kind === ChatViewModel.User
    property int fontSize: Theme.normal
    property bool expanded: false

    implicitHeight: bubble.height

    Rectangle {
        id: bubble
        x: root.isUser ? 40 : 0
        width: root.width - x
        height: content.implicitHeight + (root.isTool ? 12 : 18)
        radius: 6
        color: root.isUser ? Theme.question : root.isTool ? "transparent" : Theme.strip
        border.width: root.isTool || root.kind === ChatViewModel.Error ? 1 : 0
        border.color: root.failed || root.kind === ChatViewModel.Error ? Theme.bad : Theme.line

        Column {
            id: content
            x: 10
            y: root.isTool ? 6 : 9
            width: parent.width - 20
            spacing: 6

            AbstractButton {
                visible: root.isTool
                width: parent.width
                text: root.text
                onClicked: root.expanded = !root.expanded
                contentItem: Text {
                    text: (root.expanded ? "▾ " : "▸ ") + root.text
                          + (!root.finished ? qsTr("  running...") : root.failed ? qsTr("  failed") : "")
                    color: root.failed ? Theme.bad : root.finished ? Theme.good : Theme.accent
                    font.pixelSize: Math.max(10, root.fontSize - 1)
                }
            }
            TextEdit {
                visible: !root.isTool || root.expanded
                width: parent.width
                text: root.isTool ? root.detail : root.text
                textFormat: root.kind === ChatViewModel.Assistant ? TextEdit.MarkdownText : TextEdit.PlainText
                readOnly: true
                selectByMouse: true
                selectionColor: Theme.highlight
                selectedTextColor: Theme.highlightedText
                wrapMode: TextEdit.Wrap
                color: root.kind === ChatViewModel.Error ? Theme.bad : root.isTool ? Theme.dim : Theme.text
                font.pixelSize: root.isTool ? Math.max(10, root.fontSize - 1) : root.fontSize
            }
        }
    }
}
