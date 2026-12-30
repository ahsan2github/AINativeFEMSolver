pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Bottom status strip + drawer handle and modern unified chat composer.
Rectangle {
    id: root

    required property ChatViewModel chat
    required property CommandsViewModel commands
    required property SettingsViewModel settings
    required property bool outputOpen
    readonly property bool ready: settings.llmState === SettingsViewModel.Ready
    readonly property var latest: commands.activities.length > 0 ? commands.activities[0] : null
    readonly property color solverDotColor: settings.solverState === SettingsViewModel.Ready ? Theme.good
                                          : settings.solverState === SettingsViewModel.Failed ? Theme.bad
                                          : settings.solverState === SettingsViewModel.Starting ? Theme.warn : Theme.dim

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

    implicitHeight: strip.height + body.implicitHeight + 24
    color: Theme.panel

    // Top hairline separator
    Rectangle {
        z: 2
        width: parent.width
        height: 1
        color: Theme.line
    }

    // Status strip with solver indicator, progress bar, latest run pill, centered drawer handle, and model summary
    Rectangle {
        id: strip
        width: parent.width
        height: 32
        color: Theme.strip

        RowLayout {
            anchors.left: parent.left
            anchors.leftMargin: 14
            anchors.right: arrow.left
            anchors.rightMargin: 12
            height: parent.height
            spacing: 8

            // Live status dot with soft halo
            Item {
                implicitWidth: 14
                implicitHeight: 14
                Rectangle {
                    anchors.centerIn: parent
                    width: 14
                    height: 14
                    radius: 7
                    color: root.solverDotColor
                    opacity: 0.2
                }
                Rectangle {
                    anchors.centerIn: parent
                    width: 7
                    height: 7
                    radius: 4
                    color: root.solverDotColor
                }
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

            // Sleek slim progress bar
            ProgressBar {
                id: progressBar
                objectName: "solverProgress"
                visible: root.commands.progress >= 0
                Layout.preferredWidth: 124
                implicitHeight: 6
                value: Math.max(0, root.commands.progress)
                Accessible.name: qsTr("Progress of the solver")

                background: Rectangle {
                    implicitWidth: 124
                    implicitHeight: 6
                    radius: 3
                    color: Theme.line
                }
                contentItem: Item {
                    implicitWidth: 124
                    implicitHeight: 6
                    Rectangle {
                        width: progressBar.visualPosition * parent.width
                        height: parent.height
                        radius: 3
                        color: Theme.highlight
                    }
                }
            }

            // Clickable pill for the latest finished run when the drawer is collapsed
            AbstractButton {
                id: latestRun
                visible: !root.outputOpen && root.latest !== null
                hoverEnabled: true
                leftPadding: 9
                rightPadding: 9
                topPadding: 3
                bottomPadding: 3
                text: root.latest === null ? ""
                    : root.latest.title + (root.latest.ok ? qsTr(": show result") : qsTr(" failed: show error"))
                onClicked: root.resultsRequested()

                contentItem: Text {
                    text: latestRun.text
                    color: root.latest !== null && !root.latest.ok ? Theme.bad : Theme.accent
                    font.pixelSize: Theme.micro
                    font.weight: Font.Medium
                }
                background: Rectangle {
                    radius: Theme.radiusPill
                    color: root.latest !== null && !root.latest.ok
                         ? (latestRun.hovered ? Theme.badSoft : Theme.badSoft)
                         : (latestRun.hovered ? Theme.accentSoft : Theme.surface)
                    border.width: 1
                    border.color: root.latest !== null && !root.latest.ok ? Theme.bad
                                : (latestRun.hovered || latestRun.visualFocus ? Theme.accent : Theme.accentBorder)
                }
            }
        }

        ArrowButton {
            id: arrow
            anchors.centerIn: parent
            // Keeps its centered slot even when hidden so flanking layouts stay balanced.
            opacity: root.outputOpen ? 0 : 1
            enabled: !root.outputOpen
            text: qsTr("Show output")
            onClicked: root.outputRequested()
        }

        RowLayout {
            anchors.left: arrow.right
            anchors.leftMargin: 12
            anchors.right: parent.right
            anchors.rightMargin: 14
            height: parent.height
            spacing: 10

            Rectangle {
                visible: root.chat.running
                radius: Theme.radiusPill
                color: Theme.accentSoft
                border.width: 1
                border.color: Theme.accentBorder
                implicitWidth: chatStateLabel.implicitWidth + 14
                implicitHeight: 20

                Text {
                    id: chatStateLabel
                    anchors.centerIn: parent
                    color: Theme.accent
                    font.pixelSize: Theme.micro
                    font.weight: Font.DemiBold
                    text: root.chat.thinking ? qsTr("Thinking...") : qsTr("Working...")
                }
            }

            Text {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignRight
                elide: Text.ElideRight
                color: Theme.dim
                font.pixelSize: Theme.small
                font.weight: Font.Medium
                text: root.commands.modelSummary
            }
        }

        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width
            height: 1
            color: Theme.line
        }
    }

    ColumnLayout {
        id: body
        anchors.top: strip.bottom
        anchors.topMargin: 12
        x: 14
        width: parent.width - 28
        spacing: 10

        // Inline banner when no local LLM is loaded
        Rectangle {
            visible: !root.ready
            Layout.fillWidth: true
            implicitHeight: bannerRow.implicitHeight + 14
            radius: Theme.radiusMedium
            color: root.settings.llmState === SettingsViewModel.Failed ? Theme.badSoft : Theme.strip
            border.width: 1
            border.color: root.settings.llmState === SettingsViewModel.Failed ? Theme.bad : Theme.line

            RowLayout {
                id: bannerRow
                anchors.fill: parent
                anchors.leftMargin: 10
                anchors.rightMargin: 12
                anchors.topMargin: 7
                anchors.bottomMargin: 7
                spacing: 10

                PushButton {
                    compact: true
                    text: root.settings.llmState === SettingsViewModel.Starting ? qsTr("Loading...")
                        : root.settings.modelPath !== "" ? qsTr("Load ") + root.settings.modelName : qsTr("Choose a model")
                    highlighted: true
                    enabled: root.settings.llmState !== SettingsViewModel.Starting
                    onClicked: root.settings.modelPath !== "" ? root.settings.loadModel() : root.settingsRequested()
                }
                Text {
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                    maximumLineCount: 2
                    wrapMode: Text.Wrap
                    color: root.settings.llmState === SettingsViewModel.Failed ? Theme.bad : Theme.dim
                    font.pixelSize: Theme.small
                    text: root.settings.llmState === SettingsViewModel.Failed ? root.settings.llmMessage
                        : qsTr("Load a local language model to run thermal analyses via chat.")
                }
            }
        }

        // Unified rounded chat composer container
        Rectangle {
            id: composerBox
            Layout.fillWidth: true
            implicitHeight: Math.min(Math.max(input.implicitHeight + 16, 62), 156)
            radius: Theme.radiusLarge
            color: Theme.surface
            border.width: input.activeFocus ? 1.5 : 1
            border.color: input.activeFocus ? Theme.accent : (composerHover.hovered ? Theme.lineStrong : Theme.line)

            Behavior on border.color { ColorAnimation { duration: 110 } }
            HoverHandler { id: composerHover }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 10
                anchors.rightMargin: 8
                anchors.topMargin: 6
                anchors.bottomMargin: 6
                spacing: 8

                ScrollView {
                    id: chatInputScroll
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                    ScrollBar.vertical: OutputScrollBar {
                        x: chatInputScroll.width - width
                        y: 0
                        height: chatInputScroll.height
                    }

                    TextArea {
                        id: input
                        placeholderText: qsTr("Describe an analysis... (Enter to send, Shift+Enter for new line)")
                        placeholderTextColor: Theme.disabled
                        color: Theme.text
                        selectionColor: Theme.highlight
                        selectedTextColor: Theme.highlightedText
                        wrapMode: TextArea.Wrap
                        font.pixelSize: root.settings.chatFontSize
                        leftPadding: 4
                        rightPadding: 6
                        topPadding: 4
                        bottomPadding: 4
                        background: null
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
                    Layout.bottomMargin: 2
                    text: root.chat.running ? qsTr("Stop") : qsTr("Send")
                    iconName: root.chat.running ? "stop" : "send"
                    highlighted: !root.chat.running
                    danger: root.chat.running
                    enabled: root.chat.running || (root.ready && input.text.trim() !== "")
                    onClicked: root.chat.running ? root.chat.stop() : root.send()
                }
            }
        }
    }
}
