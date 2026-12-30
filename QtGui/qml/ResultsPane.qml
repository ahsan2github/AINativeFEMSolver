pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Structured split view: run history sidebar on the left and formatted results table on the right.
Rectangle {
    id: root

    required property CommandsViewModel commands

    color: Theme.panel

    Text {
        anchors.centerIn: parent
        visible: root.commands.activities.length === 0
        text: qsTr("Results appear here.")
        color: Theme.dim
        font.pixelSize: Theme.normal
    }

    RowLayout {
        anchors.fill: parent
        spacing: 0
        visible: root.commands.activities.length > 0

        // Run history sidebar
        Rectangle {
            Layout.preferredWidth: 268
            Layout.fillHeight: true
            color: Theme.strip

            ColumnLayout {
                anchors.fill: parent
                spacing: 0

                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: 30
                    color: Theme.strip

                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.left: parent.left
                        anchors.leftMargin: 14
                        text: qsTr("RUN HISTORY")
                        color: Theme.dim
                        font.pixelSize: 10
                        font.weight: Font.DemiBold
                        font.letterSpacing: 0.7
                    }

                    Rectangle {
                        anchors.bottom: parent.bottom
                        width: parent.width
                        height: 1
                        color: Theme.line
                    }
                }

                ListView {
                    id: history
                    objectName: "runHistory"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    model: root.commands.activities
                    ScrollBar.vertical: OutputScrollBar {}

                    delegate: ItemDelegate {
                        id: entry

                        required property int index
                        required property var modelData

                        width: ListView.view.width
                        height: 48
                        leftPadding: 14
                        rightPadding: 12
                        hoverEnabled: true
                        highlighted: root.commands.shownActivity === index
                        onClicked: root.commands.shownActivity = index
                        ToolTip.visible: hovered
                        ToolTip.delay: 600
                        ToolTip.text: modelData.arguments

                        contentItem: RowLayout {
                            spacing: 10

                            Rectangle {
                                width: 7
                                height: 7
                                radius: 4
                                Layout.alignment: Qt.AlignVCenter
                                color: entry.modelData.ok ? Theme.good : Theme.bad
                            }

                            Column {
                                Layout.fillWidth: true
                                Layout.alignment: Qt.AlignVCenter
                                spacing: 2

                                Text {
                                    width: parent.width
                                    elide: Text.ElideRight
                                    text: entry.modelData.title
                                    color: entry.modelData.ok ? Theme.text : Theme.bad
                                    font.pixelSize: Theme.small
                                    font.weight: entry.highlighted ? Font.DemiBold : Font.Medium
                                }
                                Text {
                                    width: parent.width
                                    elide: Text.ElideRight
                                    text: entry.modelData.time + " · " + (entry.modelData.byAssistant ? qsTr("Assistant") : qsTr("You"))
                                          + (entry.modelData.ok ? "" : qsTr(" · Failed"))
                                    color: Theme.dim
                                    font.pixelSize: Theme.micro
                                }
                            }
                        }

                        background: Rectangle {
                            color: entry.highlighted ? Theme.surface
                                 : entry.hovered ? Theme.hover : "transparent"

                            Rectangle {
                                visible: entry.highlighted
                                anchors.left: parent.left
                                anchors.top: parent.top
                                anchors.bottom: parent.bottom
                                width: 3
                                color: entry.modelData.ok ? Theme.accent : Theme.bad
                            }
                            Rectangle {
                                anchors.bottom: parent.bottom
                                width: parent.width
                                height: 1
                                color: Theme.line
                                opacity: 0.55
                            }
                        }
                    }
                }
            }
        }

        Rectangle {
            Layout.fillHeight: true
            implicitWidth: 1
            color: Theme.line
        }

        // Selected run details
        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

            Rectangle {
                objectName: "resultsFolderBar"
                Layout.fillWidth: true
                implicitHeight: folderRow.implicitHeight + 16
                visible: root.commands.resultsFolder !== ""
                color: Theme.strip

                RowLayout {
                    id: folderRow
                    anchors.fill: parent
                    anchors.leftMargin: 14
                    anchors.rightMargin: 14
                    anchors.topMargin: 8
                    anchors.bottomMargin: 8
                    spacing: 8

                    IconGlyph {
                        width: 14
                        height: 14
                        name: "folder"
                        color: Theme.dim
                    }
                    Text {
                        text: qsTr("Results folder:")
                        color: Theme.dim
                        font.pixelSize: Theme.small
                        font.weight: Font.Medium
                    }
                    TextEdit {
                        Layout.fillWidth: true
                        text: root.commands.resultsFolder
                        textFormat: TextEdit.PlainText
                        color: Theme.text
                        font.family: Theme.monoFamily
                        font.pixelSize: Theme.micro
                        selectionColor: Theme.highlight
                        selectedTextColor: Theme.highlightedText
                        readOnly: true
                        selectByMouse: true
                        wrapMode: TextEdit.Wrap
                    }
                    PushButton {
                        compact: true
                        iconName: "folder"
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
                Layout.leftMargin: 16
                Layout.rightMargin: 16
                Layout.topMargin: 12
                Layout.bottomMargin: 12
                clip: true
                spacing: 0
                model: root.commands.results
                ScrollBar.vertical: OutputScrollBar {}

                delegate: Rectangle {
                    id: rowCard

                    required property int index
                    required property var modelData

                    width: Math.max(0, ListView.view.width - 14)
                    implicitHeight: rowLayout.implicitHeight + 16
                    color: rowCard.index % 2 === 1 ? Theme.strip : "transparent"
                    radius: Theme.radiusSmall

                    RowLayout {
                        id: rowLayout
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        spacing: 14

                        Text {
                            Layout.preferredWidth: 170
                            Layout.alignment: Qt.AlignTop
                            text: rowCard.modelData.label
                            color: Theme.dim
                            font.pixelSize: Theme.small
                            font.weight: Font.Medium
                            wrapMode: Text.Wrap
                        }
                        TextEdit {
                            Layout.fillWidth: true
                            text: rowCard.modelData.value
                            textFormat: TextEdit.PlainText
                            color: rowCard.modelData.label === "Error" ? Theme.bad : Theme.text
                            font.family: Theme.monoFamily
                            font.pixelSize: Theme.small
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
}
