pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import Qt.labs.platform as Platform

ApplicationWindow {
    id: window

    required property CommandsViewModel commands
    required property SettingsViewModel settings
    required property ChatViewModel chat
    required property GeometryViewModel geometry
    property bool commandHidden: false      // closed with x; the next click on a tab shows it again

    property int shownAs: Window.Windowed  // or maximized: how the tray icon brings the window back

    function bringToFront() {
        if (window.visibility === Window.Minimized)
            window.visibility = window.shownAs;
        window.raise();
        window.requestActivate();
    }

    function showSettings(tab: int) {
        window.commands.selectMenu(1);
        window.commands.selectCommand(0, tab);
    }

    width: 1360
    height: 840
    minimumWidth: 900
    minimumHeight: 560
    visible: true
    title: qsTr("FEMi3D Workbench")
    color: Theme.window
    font.family: Theme.fontFamily
    font.pixelSize: Theme.normal
    onVisibilityChanged: {
        if (window.visibility !== Window.Minimized && window.visibility !== Window.Hidden)
            window.shownAs = window.visibility;
    }

    Platform.SystemTrayIcon {
        objectName: "trayIcon"
        visible: true
        tooltip: window.title
        icon.source: Qt.resolvedUrl("femi3d.png")
        onActivated: reason => {
            if (reason !== Platform.SystemTrayIcon.Context)
                window.bringToFront();
        }
        menu: Platform.Menu {
            Platform.MenuItem {
                text: qsTr("Show FEMi3D")
                onTriggered: window.bringToFront()
            }
            Platform.MenuItem {
                text: qsTr("Quit")
                onTriggered: window.close()
            }
        }
    }

    header: Column {
        MainMenu {
            width: parent.width
            commands: window.commands
        }
        ContextTabBar {
            objectName: "contextTabBar"
            width: parent.width
            commands: window.commands
        }
    }

    // The output unrolls over the part view, which keeps its size. The command panel makes room for the output.
    Item {
        id: workspace
        anchors.top: parent.top
        anchors.bottom: chatBox.top
        width: parent.width

        PartView {
            anchors.fill: parent
            anchors.leftMargin: commandPanel.visible ? commandPanel.width : 0
            note: window.commands.note
            geometry: window.geometry
            covered: output.height
        }

        Rectangle {
            id: commandPanel
            anchors.top: parent.top
            anchors.bottom: output.top
            width: Math.min(500, parent.width * 0.55)
            visible: window.commands.page !== "" && !window.commandHidden
            color: Theme.panel

            Loader {
                anchors.fill: parent
                anchors.rightMargin: 1
                sourceComponent: {
                    switch (window.commands.page) {
                    case "llm": return llmPage;
                    case "solver": return solverPage;
                    case "define_surface": return defineSurfacePage;
                    case "form": return formPage;
                    default: return null;
                    }
                }
            }

            // Crisp icon close button aligned cleanly in the panel header
            AbstractButton {
                id: closePanelButton
                z: 10
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.rightMargin: 12
                anchors.topMargin: 13
                width: 28
                height: 28
                hoverEnabled: true
                text: "×"
                Accessible.name: qsTr("Close the panel")
                ToolTip.visible: hovered
                ToolTip.delay: 500
                ToolTip.text: qsTr("Close panel")
                onClicked: window.commandHidden = true

                contentItem: Item {
                    IconGlyph {
                        anchors.centerIn: parent
                        width: 13
                        height: 13
                        name: "close"
                        color: closePanelButton.hovered ? Theme.text : Theme.dim
                    }
                }
                background: Rectangle {
                    radius: Theme.radiusSmall
                    color: closePanelButton.down ? Theme.pressed
                         : closePanelButton.hovered ? Theme.hover
                         : "transparent"
                    border.width: closePanelButton.visualFocus ? 1.5 : 0
                    border.color: Theme.accent
                    Behavior on color { ColorAnimation { duration: 100 } }
                }
            }

            Rectangle {
                anchors.right: parent.right
                width: 1
                height: parent.height
                color: Theme.line
            }
        }

        // Subtle drop edge next to the open command panel
        Rectangle {
            visible: commandPanel.visible
            anchors.left: commandPanel.right
            anchors.top: commandPanel.top
            anchors.bottom: commandPanel.bottom
            width: 8
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0.0; color: Theme.dark ? Qt.rgba(0, 0, 0, 0.28) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.06) }
                GradientStop { position: 1.0; color: "transparent" }
            }
        }

        OutputDrawer {
            id: output
            objectName: "outputDrawer"
            anchors.bottom: parent.bottom
            width: parent.width
            fullHeight: Math.round(workspace.height * 0.68)
            chat: window.chat
            commands: window.commands
            settings: window.settings
        }
    }

    ChatBox {
        id: chatBox
        anchors.bottom: parent.bottom
        width: parent.width
        chat: window.chat
        commands: window.commands
        settings: window.settings
        outputOpen: output.open
        onOutputRequested: output.open = true
        onResultsRequested: output.show(OutputDrawer.Results)
        onSent: output.followChat()
        onSettingsRequested: window.showSettings(0)
    }

    Connections {
        target: window.commands
        function onCommandChanged() { window.commandHidden = false; }
    }

    Component {
        id: formPage
        CommandForm { commands: window.commands }
    }
    Component {
        id: defineSurfacePage
        DefineSurface { commands: window.commands; geometry: window.geometry }
    }
    Component {
        id: llmPage
        LlmSettings { settings: window.settings }
    }
    Component {
        id: solverPage
        SolverSettings { settings: window.settings }
    }
}
