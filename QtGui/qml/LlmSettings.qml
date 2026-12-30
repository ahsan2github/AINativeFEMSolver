pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: root

    required property SettingsViewModel settings
    readonly property bool active: settings.llmState === SettingsViewModel.Ready || settings.llmState === SettingsViewModel.Starting
    readonly property color statusColor: settings.llmState === SettingsViewModel.Ready ? Theme.good
                                       : settings.llmState === SettingsViewModel.Failed ? Theme.bad
                                       : settings.llmState === SettingsViewModel.Starting ? Theme.warn : Theme.dim
    readonly property color statusBg: settings.llmState === SettingsViewModel.Ready ? Theme.goodSoft
                                    : settings.llmState === SettingsViewModel.Failed ? Theme.badSoft
                                    : settings.llmState === SettingsViewModel.Starting ? Theme.warnSoft : Theme.strip

    spacing: 0

    // Panel header
    Rectangle {
        Layout.fillWidth: true
        implicitHeight: 54
        color: Theme.panel

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 20
            anchors.rightMargin: 48
            spacing: 10

            Text {
                Layout.fillWidth: true
                text: qsTr("Language model")
                color: Theme.text
                font.pixelSize: Theme.heading
                font.weight: Font.DemiBold
                elide: Text.ElideRight
            }

            Rectangle {
                radius: Theme.radiusPill
                color: root.statusBg
                border.width: 1
                border.color: root.settings.llmState === SettingsViewModel.Stopped ? Theme.line : root.statusColor
                implicitWidth: pillRow.implicitWidth + 16
                implicitHeight: 24

                Row {
                    id: pillRow
                    anchors.centerIn: parent
                    spacing: 6

                    Rectangle {
                        width: 7
                        height: 7
                        radius: 4
                        anchors.verticalCenter: parent.verticalCenter
                        color: root.statusColor
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: root.settings.llmState === SettingsViewModel.Ready ? qsTr("Ready")
                            : root.settings.llmState === SettingsViewModel.Starting ? qsTr("Loading")
                            : root.settings.llmState === SettingsViewModel.Failed ? qsTr("Error")
                            : qsTr("Unloaded")
                        color: root.statusColor
                        font.pixelSize: Theme.micro
                        font.weight: Font.DemiBold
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

    ScrollView {
        id: scroll
        Layout.fillWidth: true
        Layout.fillHeight: true
        contentWidth: availableWidth
        clip: true
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        ScrollBar.vertical: OutputScrollBar {
            x: scroll.width - width
            y: 0
            height: scroll.height
        }

        ColumnLayout {
            x: 20
            y: 16
            width: Math.min(scroll.availableWidth - 40, 720)
            spacing: 14

            Text {
                Layout.fillWidth: true
                text: qsTr("The chat runs locally with llama.cpp. Choose a GGUF file of a model that supports tool calling.")
                color: Theme.dim
                font.pixelSize: Theme.small
                lineHeight: 1.35
                wrapMode: Text.WordWrap
            }

            // Model selection card
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: modelCard.implicitHeight + 28
                radius: Theme.radiusLarge
                color: Theme.surface
                border.width: 1
                border.color: Theme.line

                ColumnLayout {
                    id: modelCard
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: 14
                    spacing: 10

                    Text {
                        text: qsTr("MODEL & RUNTIME")
                        color: Theme.dim
                        font.pixelSize: 10
                        font.weight: Font.DemiBold
                        font.letterSpacing: 0.7
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 4
                        Text {
                            text: qsTr("Models found on this computer")
                            color: Theme.text
                            font.pixelSize: Theme.small
                            font.weight: Font.Medium
                        }
                        StyledComboBox {
                            id: found
                            Layout.fillWidth: true
                            enabled: !root.active
                            model: root.settings.models
                            textRole: "name"
                            valueRole: "path"
                            displayText: currentIndex < 0 ? qsTr("Choose a model") : currentText
                            currentIndex: root.settings.models.findIndex(m => m.path === root.settings.modelPath)
                            onActivated: root.settings.modelPath = currentValue
                            delegate: ItemDelegate {
                                id: modelItem
                                required property int index
                                required property var modelData
                                width: ListView.view ? ListView.view.width : found.width - 8
                                implicitHeight: 32
                                highlighted: found.highlightedIndex === index
                                hoverEnabled: true

                                contentItem: RowLayout {
                                    spacing: 8
                                    Text {
                                        Layout.fillWidth: true
                                        text: modelItem.modelData.name
                                        color: modelItem.highlighted ? Theme.accent : Theme.text
                                        font.pixelSize: Theme.normal
                                        elide: Text.ElideRight
                                    }
                                    Text {
                                        text: modelItem.modelData.size
                                        color: Theme.dim
                                        font.family: Theme.monoFamily
                                        font.pixelSize: Theme.micro
                                    }
                                }
                                background: Rectangle {
                                    radius: Theme.radiusSmall - 2
                                    color: modelItem.highlighted ? Theme.accentSoft : modelItem.hovered ? Theme.hover : "transparent"
                                }
                            }
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 4
                        Text {
                            text: qsTr("Model file")
                            color: Theme.text
                            font.pixelSize: Theme.small
                            font.weight: Font.Medium
                        }
                        PathField {
                            Layout.fillWidth: true
                            enabled: !root.active
                            path: root.settings.modelPath
                            nameFilters: [qsTr("GGUF models (*.gguf)")]
                            onPathEdited: newPath => root.settings.modelPath = newPath
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 4
                        Text {
                            text: qsTr("llama-server program (llama.cpp)")
                            color: Theme.text
                            font.pixelSize: Theme.small
                            font.weight: Font.Medium
                        }
                        PathField {
                            Layout.fillWidth: true
                            enabled: !root.active
                            path: root.settings.serverPath
                            nameFilters: [qsTr("llama-server (llama-server*)"), qsTr("All files (*)")]
                            onPathEdited: newPath => root.settings.serverPath = newPath
                        }
                    }
                }
            }

            // Inference options card
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: optionsCard.implicitHeight + 28
                radius: Theme.radiusLarge
                color: Theme.surface
                border.width: 1
                border.color: Theme.line

                ColumnLayout {
                    id: optionsCard
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: 14
                    spacing: 12

                    Text {
                        text: qsTr("INFERENCE OPTIONS")
                        color: Theme.dim
                        font.pixelSize: 10
                        font.weight: Font.DemiBold
                        font.letterSpacing: 0.7
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 12
                        Text {
                            Layout.fillWidth: true
                            text: qsTr("Context size (tokens)")
                            color: Theme.text
                            font.pixelSize: Theme.normal
                            font.weight: Font.Medium
                        }
                        StyledSpinBox {
                            enabled: !root.active
                            from: 8192
                            to: 262144
                            stepSize: 8192
                            editable: true
                            value: root.settings.contextSize
                            onValueModified: root.settings.contextSize = value
                        }
                    }

                    StyledCheckBox {
                        Layout.fillWidth: true
                        enabled: !root.active
                        text: qsTr("Let the model think before it answers (slower, usually more reliable)")
                        checked: root.settings.thinking
                        onToggled: root.settings.thinking = checked
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 12

                PushButton {
                    text: root.active ? qsTr("Unload model") : qsTr("Load model")
                    highlighted: !root.active
                    enabled: root.active || root.settings.modelPath !== ""
                    onClicked: root.active ? root.settings.unloadModel() : root.settings.loadModel()
                }
                Text {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    font.pixelSize: Theme.small
                    color: root.settings.llmState === SettingsViewModel.Failed ? Theme.bad
                         : root.settings.llmState === SettingsViewModel.Ready ? Theme.good : Theme.dim
                    text: root.settings.llmState === SettingsViewModel.Ready ? qsTr("Ready") : root.settings.llmMessage
                }
            }

            Item { implicitHeight: 24 }
        }
    }
}
