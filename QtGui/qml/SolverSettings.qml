import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ScrollView {
    id: root

    required property SettingsViewModel settings

    contentWidth: availableWidth
    clip: true

    ColumnLayout {
        x: 20
        width: Math.min(root.availableWidth - 40, 720)
        spacing: 10

        Text {
            Layout.topMargin: 16
            text: qsTr("Thermal solver")
            color: Theme.text
            font.pixelSize: Theme.heading
            font.bold: true
        }
        Text {
            Layout.fillWidth: true
            text: qsTr("The solver runs as an MCP server in its own process. Restarting it discards the current model.")
            color: Theme.dim
            wrapMode: Text.WordWrap
        }
        Label { text: qsTr("FEM3D folder") }
        PathField {
            Layout.fillWidth: true
            folder: true
            path: root.settings.solverRoot
            onPathEdited: newPath => root.settings.solverRoot = newPath
        }
        Label { text: qsTr("Python program") }
        PathField {
            Layout.fillWidth: true
            path: root.settings.python
            placeholder: qsTr("Automatic: the Python the solver was built for")
            onPathEdited: newPath => root.settings.python = newPath
        }
        RowLayout {
            spacing: 12
            Button {
                text: root.settings.solverState === SettingsViewModel.Ready ? qsTr("Restart solver") : qsTr("Start solver")
                enabled: root.settings.solverState !== SettingsViewModel.Starting
                onClicked: root.settings.startSolver()
            }
            Text {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: root.settings.solverState === SettingsViewModel.Failed ? Theme.bad
                     : root.settings.solverState === SettingsViewModel.Ready ? Theme.good : Theme.dim
                text: root.settings.solverState === SettingsViewModel.Ready ? qsTr("Connected") : root.settings.solverMessage
            }
        }
    }
}
