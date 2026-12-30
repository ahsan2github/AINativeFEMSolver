pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Everything that was run, by the user or the assistant, and the result of the selected entry.
Rectangle {
    id: root

    required property CommandsViewModel commands

    color: Theme.panel

    Text {
        anchors.centerIn: parent
        visible: root.commands.activities.length === 0
        text: qsTr("Results appear here.")
        color: Theme.dim
    }

    RowLayout {
        anchors.fill: parent
        spacing: 0
        visible: root.commands.activities.length > 0

        ListView {
            id: history
            objectName: "runHistory"
            Layout.preferredWidth: 250
            Layout.fillHeight: true
            clip: true
            model: root.commands.activities
            ScrollBar.vertical: OutputScrollBar {}

            delegate: ItemDelegate {
                id: entry

                required property int index
                required property var modelData

                width: ListView.view.width
                height: 40
                highlighted: root.commands.shownActivity === index
                onClicked: root.commands.shownActivity = index
                ToolTip.visible: hovered
                ToolTip.delay: 600
                ToolTip.text: modelData.arguments

                contentItem: Column {
                    Text {
                        width: parent.width
                        elide: Text.ElideRight
                        text: entry.modelData.title
                        color: entry.modelData.ok ? Theme.text : Theme.bad
                    }
                    Text {
                        text: entry.modelData.time + "  " + (entry.modelData.byAssistant ? qsTr("Assistant") : qsTr("You"))
                              + (entry.modelData.ok ? "" : qsTr("  failed"))
                        color: Theme.dim
                        font.pixelSize: 11
                    }
                }
                background: Rectangle {
                    color: entry.highlighted ? Theme.raised : entry.hovered ? Theme.strip : "transparent"
                }
            }
        }
        Rectangle {
            Layout.fillHeight: true
            implicitWidth: 1
            color: Theme.line
        }
        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

            Rectangle {
                objectName: "resultsFolderBar"
                Layout.fillWidth: true
                implicitHeight: folderRow.implicitHeight + 12
                visible: root.commands.resultsFolder !== ""
                color: Theme.strip

                RowLayout {
                    id: folderRow
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 10
                    spacing: 8

                    Text {
                        text: qsTr("Results folder:")
                        color: Theme.dim
                        font.pixelSize: Theme.small
                    }
                    TextEdit {
                        Layout.fillWidth: true
                        text: root.commands.resultsFolder
                        textFormat: TextEdit.PlainText
                        color: Theme.text
                        font.pixelSize: Theme.small
                        selectionColor: Theme.highlight
                        selectedTextColor: Theme.highlightedText
                        readOnly: true
                        selectByMouse: true
                        wrapMode: TextEdit.Wrap
                    }
                    PushButton {
                        text: qsTr("Open folder")
                        onClicked: root.commands.openResultsFolder()
                    }
                }
            }
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 1
                visible: root.commands.resultsFolder !== ""
                color: Theme.line
            }
            ListView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.margins: 10
                clip: true
                spacing: 6
                model: root.commands.results
                ScrollBar.vertical: OutputScrollBar {}

                delegate: RowLayout {
                    id: row

                    required property var modelData

                    width: ListView.view.width - 20
                    spacing: 12

                    Text {
                        Layout.preferredWidth: 170
                        Layout.alignment: Qt.AlignTop
                        text: row.modelData.label
                        color: Theme.dim
                        wrapMode: Text.Wrap
                    }
                    TextEdit {
                        Layout.fillWidth: true
                        text: row.modelData.value
                        textFormat: TextEdit.PlainText
                        color: Theme.text
                        selectionColor: Theme.highlight
                        selectedTextColor: Theme.highlightedText
                        readOnly: true
                        selectByMouse: true
                        wrapMode: TextEdit.Wrap
                    }
                }
            }
        }
    }
}
