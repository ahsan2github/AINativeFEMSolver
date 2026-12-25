import QtQuick
import QtQuick.Controls

// The 3D view of the current model.
Item {
    id: root

    required property GeometryViewModel geometry
    property string note
    property real covered: 0        // height at the bottom that lies under the output
    readonly property bool empty: geometry.file === ""

    PartViewItem {
        id: view
        objectName: "partViewItem"
        anchors.fill: parent
        file: root.geometry.file
        background: Theme.window
        edges: Theme.dim
    }

    Text {
        anchors.horizontalCenter: parent.horizontalCenter
        y: (parent.height - root.covered - height) / 2
        width: Math.min(parent.width - 48, 460)
        visible: root.empty || view.error !== ""
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.WordWrap
        color: root.geometry.message !== "" || view.error !== "" ? Theme.bad : Theme.dim
        font.pixelSize: 15
        text: view.error !== "" ? qsTr("The part cannot be drawn: ") + view.error
            : root.geometry.message !== "" ? qsTr("The part cannot be shown: ") + root.geometry.message
            : root.note !== "" ? root.note
            : qsTr("No part yet. Choose a command above, or describe the analysis in the chat below.")
    }

    Row {
        anchors.top: parent.top
        anchors.right: parent.right
        anchors.margins: 8
        spacing: 6
        visible: !root.empty

        Button {
            text: qsTr("Fit")
            ToolTip.visible: hovered
            ToolTip.delay: 600
            ToolTip.text: qsTr("Show the whole part (or double-click it). Drag: rotate. Right button: move. Wheel: zoom.")
            onClicked: view.fit()
        }
        Button {
            text: qsTr("Reset view")
            onClicked: view.lookFromCorner()
        }
    }
}
