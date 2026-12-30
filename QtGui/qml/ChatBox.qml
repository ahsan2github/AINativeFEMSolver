pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// The bottom of the window: a strip with the state and the arrow that unrolls the output, and the input below it.
Rectangle {
    id: root

    required property ChatViewModel chat
    required property CommandsViewModel commands
    required property SettingsViewModel settings
    required property bool outputOpen
    readonly property bool ready: settings.llmState === SettingsViewModel.Ready
    readonly property var latest: commands.activities.length > 0 ? commands.activities[0] : null

    signal outputRequested
    signal resultsRequested
    signal settingsRequested
    signal sent

    function send() {
        if (!root.ready || root.chat.running || input.text.trim() === "")
            return;
        root.chat.send(input.text);
        input.clear();
        root.sent();
    }

    implicitHeight: strip.height + body.implicitHeight + 20
    color: Theme.panel

    Rectangle {
        id: strip
        width: parent.width
        height: 28
        color: Theme.strip

        RowLayout {
            anchors.left: parent.left
            anchors.leftMargin: 12
            anchors.right: arrow.left
            anchors.rightMargin: 12
            height: parent.height
            spacing: 8

            Rectangle {
                implicitWidth: 8
                implicitHeight: 8
                radius: 4
                color: root.settings.solverState === SettingsViewModel.Ready ? Theme.good
                     : root.settings.solverState === SettingsViewModel.Failed ? Theme.bad : Theme.dim
            }
            Text {
                Layout.fillWidth: true
                elide: Text.ElideRight
                color: Theme.dim
                font.pixelSize: Theme.small
                text: {
                    switch (root.settings.solverState) {
                    case SettingsViewModel.Ready: return !root.commands.busy ? root.settings.solverMessage || qsTr("Solver ready")
                                                                   : root.commands.progressText || qsTr("Solver working...");
                    case SettingsViewModel.Failed: return qsTr("Solver not running: ") + root.settings.solverMessage;
                    case SettingsViewModel.Starting: return root.settings.solverMessage;
                    default: return qsTr("Solver stopped");
                    }
                }
            }
            ProgressBar {
                objectName: "solverProgress"
                visible: root.commands.progress >= 0
                Layout.preferredWidth: 120
                value: Math.max(0, root.commands.progress)
                Accessible.name: qsTr("Progress of the solver")
            }
            // With the output collapsed, this is how a finished run is noticed.
            AbstractButton {
                id: latestRun
                visible: !root.outputOpen && root.latest !== null
                text: root.latest === null ? ""
                    : root.latest.title + (root.latest.ok ? qsTr(": show result") : qsTr(" failed: show error"))
                onClicked: root.resultsRequested()
                contentItem: Text {
                    text: latestRun.text
                    color: root.latest !== null && !root.latest.ok ? Theme.bad : Theme.accent
                    font.pixelSize: Theme.small
                    font.underline: latestRun.hovered || latestRun.visualFocus
                }
            }
        }
        ArrowButton {
            id: arrow
            anchors.centerIn: parent
            // Takes its place even when hidden: the texts beside it are laid out around it.
            opacity: root.outputOpen ? 0 : 1
            enabled: !root.outputOpen
            text: qsTr("Show output")
            onClicked: root.outputRequested()
        }
        RowLayout {
            anchors.left: arrow.right
            anchors.leftMargin: 12
            anchors.right: parent.right
            anchors.rightMargin: 12
            height: parent.height
            spacing: 8

            Text {
                visible: root.chat.running
                color: Theme.accent
                font.pixelSize: Theme.small
                text: root.chat.thinking ? qsTr("Thinking...") : qsTr("Working...")
            }
            Text {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignRight
                elide: Text.ElideRight
                color: Theme.text
                font.pixelSize: Theme.small
                text: root.commands.modelSummary
            }
        }
    }

    ColumnLayout {
        id: body
        anchors.top: strip.bottom
        anchors.topMargin: 10
        x: 10
        width: parent.width - 20
        spacing: 8

        RowLayout {
            visible: !root.ready
            spacing: 8
            PushButton {
                text: root.settings.llmState === SettingsViewModel.Starting ? qsTr("Loading...")
                    : root.settings.modelPath !== "" ? qsTr("Load ") + root.settings.modelName : qsTr("Choose a model")
                highlighted: true
                enabled: root.settings.llmState !== SettingsViewModel.Starting
                onClicked: root.settings.modelPath !== "" ? root.settings.loadModel() : root.settingsRequested()
            }
            Text {
                Layout.fillWidth: true
                elide: Text.ElideRight
                maximumLineCount: 3
                wrapMode: Text.Wrap
                color: root.settings.llmState === SettingsViewModel.Failed ? Theme.bad : Theme.dim
                font.pixelSize: Theme.small
                text: root.settings.llmState === SettingsViewModel.Failed ? root.settings.llmMessage
                    : qsTr("The chat needs a language model.")
            }
        }
        RowLayout {
            spacing: 8
            ScrollView {
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(Math.max(input.implicitHeight, 64), 160)
                TextArea {
                    id: input
                    placeholderText: qsTr("Describe the analysis. Enter sends, Shift+Enter starts a new line.")
                    wrapMode: TextArea.Wrap
                    font.pixelSize: root.settings.chatFontSize
                    Accessible.name: qsTr("Message to the assistant")
                    Keys.onPressed: event => {
                        const enter = event.key === Qt.Key_Return || event.key === Qt.Key_Enter;
                        if (enter && !(event.modifiers & Qt.ShiftModifier)) {
                            event.accepted = true;
                            root.send();
                        }
                    }
                }
            }
            PushButton {
                Layout.alignment: Qt.AlignBottom
                text: root.chat.running ? qsTr("Stop") : qsTr("Send")
                highlighted: !root.chat.running
                enabled: root.chat.running || (root.ready && input.text.trim() !== "")
                onClicked: root.chat.running ? root.chat.stop() : root.send()
            }
        }
    }
}
