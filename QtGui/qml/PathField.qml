import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts

// A path input that can be typed directly or picked via native file/folder dialog.
RowLayout {
    id: root

    property string path
    property bool folder: false
    property bool hasError: false
    property var nameFilters: [qsTr("All files (*)")]
    property string placeholder

    signal pathEdited(string newPath)

    spacing: 8

    function picked(url: url) {
        const chosen = Paths.fromUrl(url);
        root.path = chosen;
        root.pathEdited(chosen);
    }

    StyledTextField {
        Layout.fillWidth: true
        text: root.path
        hasError: root.hasError
        placeholderText: root.placeholder
        onEditingFinished: if (text !== root.path) root.pathEdited(text)
    }
    PushButton {
        iconName: "folder"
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
