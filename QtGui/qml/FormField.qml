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
    columnSpacing: 14
    rowSpacing: 4

    Row {
        Layout.preferredWidth: 148
        Layout.alignment: Qt.AlignVCenter
        spacing: 2

        Text {
            width: Math.min(implicitWidth, 138)
            text: root.modelData.label
            color: Theme.text
            font.pixelSize: Theme.normal
            font.weight: Font.Medium
            wrapMode: Text.WordWrap
        }
        Text {
            visible: root.modelData.required
            text: "*"
            color: Theme.accent
            font.pixelSize: Theme.normal
            font.weight: Font.Bold
        }
    }

    Loader {
        Layout.fillWidth: true
        sourceComponent: root.modelData.kind === "boolean" ? toggleEditor
                       : root.modelData.kind === "choice" ? choiceEditor
                       : root.modelData.picksFile ? fileEditor : textEditor
    }

    Item { Layout.preferredWidth: 148 }

    Text {
        Layout.fillWidth: true
        visible: text !== ""
        text: root.error !== "" ? root.error : root.modelData.description
        color: root.error !== "" ? Theme.bad : Theme.dim
        font.pixelSize: Theme.micro
        lineHeight: 1.3
        wrapMode: Text.WordWrap
    }

    Component {
        id: textEditor
        StyledTextField {
            text: root.commands.value(root.modelData.name)
            hasError: root.error !== ""
            Accessible.name: root.modelData.label
            onTextEdited: root.commands.setValue(root.modelData.name, text)
            onAccepted: root.commands.run()
        }
    }

    Component {
        id: toggleEditor
        Item {
            implicitHeight: toggle.implicitHeight
            SegmentedToggle {
                id: toggle
                value: root.commands.value(root.modelData.name) === "true"
                accessiblePrefix: root.modelData.label
                onToggledValue: newValue => root.commands.setValue(root.modelData.name, newValue ? "true" : "false")
            }
        }
    }

    Component {
        id: choiceEditor
        StyledComboBox {
            model: [""].concat(root.modelData.choices)
            hasError: root.error !== ""
            currentIndex: Math.max(0, root.modelData.choices.indexOf(root.commands.value(root.modelData.name)) + 1)
            Accessible.name: root.modelData.label
            onActivated: root.commands.setValue(root.modelData.name, currentText)
        }
    }

    Component {
        id: fileEditor
        PathField {
            path: root.commands.value(root.modelData.name)
            hasError: root.error !== ""
            onPathEdited: newPath => root.commands.setValue(root.modelData.name, newPath)
        }
    }
}
