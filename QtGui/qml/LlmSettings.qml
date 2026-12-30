pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ScrollView {
    id: root

    required property SettingsViewModel settings
    readonly property bool active: settings.llmState === SettingsViewModel.Ready || settings.llmState === SettingsViewModel.Starting

    contentWidth: availableWidth
    clip: true

    ColumnLayout {
        x: 20
        width: Math.min(root.availableWidth - 40, 720)
        spacing: 10

        Text {
            Layout.topMargin: 16
            text: qsTr("Language model")
            color: Theme.text
            font.pixelSize: Theme.heading
            font.bold: true
        }
        Text {
            Layout.fillWidth: true
            text: qsTr("The chat runs on this computer with llama.cpp. Choose a GGUF file of a model that supports tool calling.")
            color: Theme.dim
            wrapMode: Text.WordWrap
        }

        Label { text: qsTr("Models found on this computer") }
        ComboBox {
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
                required property int index
                required property var modelData
                width: ListView.view.width
                text: modelData.name + "   " + modelData.size
                highlighted: found.highlightedIndex === index
            }
        }
        Label { text: qsTr("Model file") }
        PathField {
            Layout.fillWidth: true
            enabled: !root.active
            path: root.settings.modelPath
            nameFilters: [qsTr("GGUF models (*.gguf)")]
            onPathEdited: newPath => root.settings.modelPath = newPath
        }
        Label { text: qsTr("llama-server program (llama.cpp)") }
        PathField {
            Layout.fillWidth: true
            enabled: !root.active
            path: root.settings.serverPath
            nameFilters: [qsTr("llama-server (llama-server*)"), qsTr("All files (*)")]
            onPathEdited: newPath => root.settings.serverPath = newPath
        }
        Label { text: qsTr("Context size (tokens)") }
        SpinBox {
            enabled: !root.active
            from: 8192
            to: 262144
            stepSize: 8192
            editable: true
            value: root.settings.contextSize
            onValueModified: root.settings.contextSize = value
        }
        CheckBox {
            enabled: !root.active
            text: qsTr("Let the model think before it answers (slower, usually more reliable)")
            checked: root.settings.thinking
            onToggled: root.settings.thinking = checked
        }
        RowLayout {
            Layout.bottomMargin: 20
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
                color: root.settings.llmState === SettingsViewModel.Failed ? Theme.bad
                     : root.settings.llmState === SettingsViewModel.Ready ? Theme.good : Theme.dim
                text: root.settings.llmState === SettingsViewModel.Ready ? qsTr("Ready") : root.settings.llmMessage
            }
        }
    }
}
