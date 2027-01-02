import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: root

    required property SettingsViewModel settings
    readonly property color statusColor: settings.solverState === SettingsViewModel.Ready ? Theme.good
                                       : settings.solverState === SettingsViewModel.Failed ? Theme.bad
                                       : settings.solverState === SettingsViewModel.Starting ? Theme.warn : Theme.dim
    readonly property color statusBg: settings.solverState === SettingsViewModel.Ready ? Theme.goodSoft
                                    : settings.solverState === SettingsViewModel.Failed ? Theme.badSoft
                                    : settings.solverState === SettingsViewModel.Starting ? Theme.warnSoft : Theme.strip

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
                text: qsTr("Thermal solver")
                color: Theme.text
                font.pixelSize: Theme.heading
                font.weight: Font.DemiBold
                elide: Text.ElideRight
            }

            Rectangle {
                radius: Theme.radiusPill
                color: root.statusBg
                border.width: 1
                border.color: root.settings.solverState === SettingsViewModel.Stopped ? Theme.line : root.statusColor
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
                        text: root.settings.solverState === SettingsViewModel.Ready ? qsTr("Connected")
                            : root.settings.solverState === SettingsViewModel.Starting ? qsTr("Starting")
                            : root.settings.solverState === SettingsViewModel.Failed ? qsTr("Error")
                            : qsTr("Stopped")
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
                text: qsTr("The solver runs in its own isolated process. Restarting it discards the current model.")
                color: Theme.dim
                font.pixelSize: Theme.small
                lineHeight: 1.35
                wrapMode: Text.WordWrap
            }

            Rectangle {
                Layout.fillWidth: true
                implicitHeight: pathsCard.implicitHeight + 28
                radius: Theme.radiusLarge
                color: Theme.surface
                border.width: 1
                border.color: Theme.line

                ColumnLayout {
                    id: pathsCard
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: 14
                    spacing: 10

                    Text {
                        text: qsTr("ENVIRONMENT")
                        color: Theme.dim
                        font.pixelSize: 10
                        font.weight: Font.DemiBold
                        font.letterSpacing: 0.7
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 4
                        Text {
                            text: qsTr("FEMi3D folder")
                            color: Theme.text
                            font.pixelSize: Theme.small
                            font.weight: Font.Medium
                        }
                        PathField {
                            Layout.fillWidth: true
                            folder: true
                            path: root.settings.solverRoot
                            onPathEdited: newPath => root.settings.solverRoot = newPath
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 4
                        Text {
                            text: qsTr("Python program")
                            color: Theme.text
                            font.pixelSize: Theme.small
                            font.weight: Font.Medium
                        }
                        PathField {
                            Layout.fillWidth: true
                            path: root.settings.python
                            placeholder: qsTr("Automatic: the Python the solver was built for")
                            onPathEdited: newPath => root.settings.python = newPath
                        }
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 12

                PushButton {
                    text: root.settings.solverState === SettingsViewModel.Ready ? qsTr("Restart solver") : qsTr("Start solver")
                    highlighted: root.settings.solverState !== SettingsViewModel.Ready
                    enabled: root.settings.solverState !== SettingsViewModel.Starting
                    onClicked: root.settings.startSolver()
                }
                Text {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    font.pixelSize: Theme.small
                    color: root.settings.solverState === SettingsViewModel.Failed ? Theme.bad
                         : root.settings.solverState === SettingsViewModel.Ready ? Theme.good : Theme.dim
                    text: root.settings.solverState === SettingsViewModel.Ready ? qsTr("Connected") : root.settings.solverMessage
                }
            }

            Item { implicitHeight: 24 }
        }
    }
}
