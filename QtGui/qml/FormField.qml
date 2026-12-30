pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

GridLayout {
    id: root

    required property var modelData
    required property CommandsViewModel commands
    readonly property string error: commands.errors[modelData.name] ?? ""

    columns: 2
    columnSpacing: 12
    rowSpacing: 3

    Text {
        Layout.preferredWidth: 170
        Layout.alignment: Qt.AlignVCenter
        text: root.modelData.label + (root.modelData.required ? " *" : "")
        color: Theme.text
        wrapMode: Text.WordWrap
    }
    Loader {
        Layout.fillWidth: true
        sourceComponent: root.modelData.kind === "boolean" ? radioEditor
                       : root.modelData.kind === "choice" ? choiceEditor
                       : root.modelData.picksFile ? fileEditor : textEditor
    }
    Item { Layout.preferredWidth: 170 }
    Text {
        Layout.fillWidth: true
        text: root.error !== "" ? root.error : root.modelData.description
        color: root.error !== "" ? Theme.bad : Theme.dim
        font.pixelSize: Theme.small
        wrapMode: Text.WordWrap
    }

    Component {
        id: textEditor
        TextField {
            text: root.commands.value(root.modelData.name)
            Accessible.name: root.modelData.label
            onTextEdited: root.commands.setValue(root.modelData.name, text)
            onAccepted: root.commands.run()
        }
    }
    Component {
        id: radioEditor
        Row {
            spacing: 16
            RadioButton {
                text: qsTr("On")
                checked: root.commands.value(root.modelData.name) === "true"
                Accessible.name: root.modelData.label + " " + text
                onToggled: if (checked) root.commands.setValue(root.modelData.name, "true")
            }
            RadioButton {
                text: qsTr("Off")
                checked: root.commands.value(root.modelData.name) !== "true"
                Accessible.name: root.modelData.label + " " + text
                onToggled: if (checked) root.commands.setValue(root.modelData.name, "false")
            }
        }
    }
    Component {
        id: choiceEditor
        ComboBox {
            model: [""].concat(root.modelData.choices)
            currentIndex: Math.max(0, root.modelData.choices.indexOf(root.commands.value(root.modelData.name)) + 1)
            Accessible.name: root.modelData.label
            onActivated: root.commands.setValue(root.modelData.name, currentText)
        }
    }
    Component {
        id: fileEditor
        PathField {
            path: root.commands.value(root.modelData.name)
            onPathEdited: newPath => root.commands.setValue(root.modelData.name, newPath)
        }
    }
}
