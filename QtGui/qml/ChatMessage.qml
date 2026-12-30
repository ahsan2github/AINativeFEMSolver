import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// One entry of the conversation: distinct modern bubbles for User, Assistant, collapsible Tool calls, and Errors.
Item {
    id: root

    required property int kind
    required property string text
    required property string detail
    required property bool finished
    required property bool failed
    readonly property bool isTool: kind === ChatViewModel.Tool
    readonly property bool isUser: kind === ChatViewModel.User
    readonly property bool isError: kind === ChatViewModel.Error
    property int fontSize: Theme.normal
    property bool expanded: false

    implicitHeight: bubble.height

    Rectangle {
        id: bubble
        x: root.isUser ? Math.max(48, root.width * 0.14) : 0
        width: root.isUser ? root.width - x : root.width
        height: content.implicitHeight + (root.isTool ? 16 : 22)
        radius: root.isTool ? Theme.radiusMedium : Theme.radiusLarge
        color: root.isUser ? Theme.question
             : root.isError ? Theme.badSoft
             : root.isTool ? Theme.strip
             : Theme.surface
        border.width: 1
        border.color: (root.failed || root.isError) ? Theme.bad
                    : root.isUser ? Theme.accentBorder
                    : Theme.line

        Column {
            id: content
            x: 14
            y: root.isTool ? 8 : 11
            width: parent.width - 28
            spacing: 6

            // Role header for non-tool messages
            Row {
                visible: !root.isTool
                spacing: 6

                IconGlyph {
                    visible: root.kind === ChatViewModel.Assistant
                    anchors.verticalCenter: parent.verticalCenter
                    width: 12
                    height: 12
                    name: "sparkle"
                    color: Theme.accent
                }

                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: root.isUser ? qsTr("YOU")
                        : root.isError ? qsTr("ERROR")
                        : qsTr("ASSISTANT")
                    color: root.isError ? Theme.bad : (root.isUser ? Theme.accent : Theme.dim)
                    font.pixelSize: 10
                    font.weight: Font.DemiBold
                    font.letterSpacing: 0.7
                }
            }

            // Collapsible tool-call header
            AbstractButton {
                id: toolHeader
                visible: root.isTool
                width: parent.width
                implicitHeight: toolRow.implicitHeight
                hoverEnabled: true
                text: root.text
                onClicked: root.expanded = !root.expanded

                contentItem: RowLayout {
                    id: toolRow
                    spacing: 8

                    IconGlyph {
                        width: 12
                        height: 12
                        name: root.expanded ? "chevron-down" : "chevron-right"
                        color: Theme.dim
                    }
                    Text {
                        Layout.fillWidth: true
                        elide: Text.ElideRight
                        text: root.text
                        color: Theme.text
                        font.family: Theme.monoFamily
                        font.pixelSize: Math.max(11, root.fontSize - 1)
                        font.weight: Font.Medium
                    }
                    Rectangle {
                        radius: Theme.radiusPill
                        color: root.failed ? Theme.badSoft
                             : root.finished ? Theme.goodSoft : Theme.accentSoft
                        implicitWidth: statusBadgeText.implicitWidth + 12
                        implicitHeight: 19

                        Text {
                            id: statusBadgeText
                            anchors.centerIn: parent
                            text: !root.finished ? qsTr("Running") : root.failed ? qsTr("Failed") : qsTr("Done")
                            color: root.failed ? Theme.bad : root.finished ? Theme.good : Theme.accent
                            font.pixelSize: 10
                            font.weight: Font.DemiBold
                        }
                    }
                }
                background: Item {}
            }

            // Message body or expanded tool detail block
            Rectangle {
                visible: !root.isTool || root.expanded
                width: parent.width
                implicitHeight: messageBody.implicitHeight + (root.isTool ? 16 : 0)
                radius: root.isTool ? Theme.radiusSmall : 0
                color: root.isTool ? Theme.surface : "transparent"
                border.width: root.isTool ? 1 : 0
                border.color: Theme.line

                TextEdit {
                    id: messageBody
                    x: root.isTool ? 10 : 0
                    y: root.isTool ? 8 : 0
                    width: parent.width - (root.isTool ? 20 : 0)
                    text: root.isTool ? root.detail : root.text
                    textFormat: root.kind === ChatViewModel.Assistant ? TextEdit.MarkdownText : TextEdit.PlainText
                    readOnly: true
                    selectByMouse: true
                    selectionColor: Theme.highlight
                    selectedTextColor: Theme.highlightedText
                    wrapMode: TextEdit.Wrap
                    color: root.isError ? Theme.bad : root.isTool ? Theme.dim : Theme.text
                    font.family: root.isTool ? Theme.monoFamily : Theme.fontFamily
                    font.pixelSize: root.isTool ? Math.max(11, root.fontSize - 2) : root.fontSize
                }
            }
        }
    }
}
