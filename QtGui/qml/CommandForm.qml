pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// The form of the selected command. Its fields come from the solver's tool schema.
ColumnLayout {
    id: root

    required property CommandsViewModel commands
    property bool showHeader: true

    spacing: 0

    // Panel header
    Rectangle {
        visible: root.showHeader
        Layout.fillWidth: true
        implicitHeight: 54
        color: Theme.panel

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 20
            anchors.rightMargin: 48
            spacing: 12

            Text {
                Layout.fillWidth: true
                text: root.commands.currentCommand
                color: Theme.text
                font.pixelSize: Theme.heading
                font.weight: Font.DemiBold
                elide: Text.ElideRight
            }
            PushButton {
                Layout.preferredWidth: 100
                text: root.commands.cancellable ? qsTr("Cancel") : root.commands.busy ? qsTr("Working...") : qsTr("Apply")
                enabled: root.commands.cancellable || !root.commands.busy
                highlighted: !root.commands.busy
                danger: root.commands.cancellable
                onClicked: root.commands.cancellable ? root.commands.cancel() : root.commands.run()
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
                visible: text !== ""
                text: root.commands.description
                color: Theme.dim
                font.pixelSize: Theme.small
                lineHeight: 1.35
                wrapMode: Text.WordWrap
            }

            Repeater {
                model: root.commands.fields

                FormField {
                    Layout.fillWidth: true
                    commands: root.commands
                }
            }
            Item { implicitHeight: 24 }
        }
    }
}
