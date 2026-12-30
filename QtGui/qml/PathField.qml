import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts

// A path that can be typed or picked.
RowLayout {
    id: root

    property string path
    property bool folder: false
    property var nameFilters: [qsTr("All files (*)")]
    property string placeholder

    signal pathEdited(string newPath)

    function picked(url: url) {
        const chosen = Paths.fromUrl(url);
        root.path = chosen;
        root.pathEdited(chosen);
    }

    TextField {
        Layout.fillWidth: true
        text: root.path
        placeholderText: root.placeholder
        onEditingFinished: if (text !== root.path) root.pathEdited(text)
    }
    PushButton {
        text: qsTr("Browse...")
        onClicked: root.folder ? folderDialog.open() : fileDialog.open()
    }
    FileDialog {
        id: fileDialog
        nameFilters: root.nameFilters
        onAccepted: root.picked(selectedFile)
    }
    FolderDialog {
        id: folderDialog
        onAccepted: root.picked(selectedFolder)
    }
}
