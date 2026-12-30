pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls

ApplicationWindow {
    id: window

    required property CommandsViewModel commands
    required property SettingsViewModel settings
    required property ChatViewModel chat
    required property GeometryViewModel geometry
    property bool commandHidden: false      // closed with x; the next click on a tab shows it again

    function showSettings(tab: int) {
        window.commands.selectMenu(1);
        window.commands.selectCommand(0, tab);
    }

    width: 1360
    height: 840
    minimumWidth: 900
    minimumHeight: 560
    visible: true
    title: qsTr("FEM3D Workbench")
    color: Theme.window
    font.pixelSize: Theme.normal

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
                anchors.rightMargin: 28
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
            ToolButton {
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 4
                width: 26
                height: 26
                text: "×"
                Accessible.name: qsTr("Close the panel")
                onClicked: window.commandHidden = true
            }
            Rectangle {
                anchors.right: parent.right
                width: 1
                height: parent.height
                color: Theme.line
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
