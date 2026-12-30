pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// The form of the selected command. Its fields come from the solver's tool schema.
ColumnLayout {
    id: root

    required property CommandsViewModel commands

    spacing: 0

    RowLayout {
        Layout.fillWidth: true
        Layout.maximumWidth: 740
        Layout.leftMargin: 20
        Layout.rightMargin: 20
        Layout.topMargin: 14
        spacing: 12

        Text {
            Layout.fillWidth: true
            text: root.commands.currentCommand
            color: Theme.text
            font.pixelSize: Theme.heading
            font.bold: true
        }
        PushButton {
            Layout.preferredWidth: 110
            text: root.commands.cancellable ? qsTr("Cancel") : root.commands.busy ? qsTr("Working...") : qsTr("Run")
            enabled: root.commands.cancellable || !root.commands.busy
            highlighted: !root.commands.busy
            onClicked: root.commands.cancellable ? root.commands.cancel() : root.commands.run()
        }
    }

    ScrollView {
        id: scroll
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.topMargin: 10
        contentWidth: availableWidth
        clip: true

        ColumnLayout {
            x: 20
            width: Math.min(scroll.availableWidth - 40, 720)
            spacing: 12

            Text {
                Layout.fillWidth: true
                text: root.commands.description
                color: Theme.dim
                wrapMode: Text.WordWrap
            }
            Repeater {
                model: root.commands.fields

                FormField {
                    Layout.fillWidth: true
                    commands: root.commands
                }
            }
            Item { implicitHeight: 8 }
        }
    }
}
