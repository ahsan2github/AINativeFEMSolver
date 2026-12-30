import QtQuick
import QtQuick.Controls

// The 3D viewport with a refined empty-state card and a floating translucent HUD toolbar.
Item {
    id: root

    required property GeometryViewModel geometry
    property string note
    property real covered: 0        // height at the bottom that lies under the output
    readonly property bool empty: geometry.file === ""
    readonly property bool hasError: root.geometry.message !== "" || view.error !== ""

    PartViewItem {
        id: view
        objectName: "partViewItem"
        anchors.fill: parent
        file: root.geometry.file
        meshFile: root.geometry.meshFile
        meshVisible: meshToggle.checked
        background: Theme.window
        edges: Theme.edges
        onSelectedFacesChanged: root.geometry.setSelectedFaces(selectedFaces)
    }

    Connections {
        target: root.geometry
        function onClearSelectionRequested() { view.clearSelection(); }
    }

    // Refined centered empty / note / error card
    Rectangle {
        anchors.horizontalCenter: parent.horizontalCenter
        y: Math.max(16, (parent.height - root.covered - height) / 2)
        width: Math.min(parent.width - 48, 420)
        implicitHeight: emptyCol.implicitHeight + 44
        visible: (root.empty || view.error !== "") && (parent.height - root.covered >= height + 20)
        radius: Theme.radiusLarge + 2
        color: root.hasError ? Theme.badSoft : Theme.panel
        border.width: 1
        border.color: root.hasError ? Theme.bad : Theme.line

        Column {
            id: emptyCol
            anchors.centerIn: parent
            width: parent.width - 48
            spacing: 10

            Rectangle {
                anchors.horizontalCenter: parent.horizontalCenter
                width: 44
                height: 44
                radius: 12
                color: root.hasError ? Theme.badSoft : Theme.accentSoft
                border.width: 1
                border.color: root.hasError ? Theme.bad : Theme.accentBorder

                IconGlyph {
                    anchors.centerIn: parent
                    width: 22
                    height: 22
                    name: "cube"
                    color: root.hasError ? Theme.bad : Theme.accent
                    strokeWidth: 1.5
                }
            }

            Text {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                color: root.hasError ? Theme.bad : Theme.text
                font.pixelSize: Theme.subheading + 1
                font.weight: Font.DemiBold
                text: root.hasError ? qsTr("Unable to display part")
                    : root.note !== "" ? qsTr("Coming soon")
                    : qsTr("No 3D geometry loaded")
            }

            Text {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                lineHeight: 1.35
                color: root.hasError ? Theme.bad : Theme.dim
                font.pixelSize: Theme.normal
                text: view.error !== "" ? qsTr("The part cannot be drawn: ") + view.error
                    : root.geometry.message !== "" ? qsTr("The part cannot be shown: ") + root.geometry.message
                    : root.note !== "" ? root.note
                    : qsTr("Import a CAD file or load a mesh from the toolbar above, or describe an analysis in the assistant below.")
            }
        }
    }

    // Floating translucent HUD toolbar for viewport actions
    Rectangle {
        anchors.top: parent.top
        anchors.right: parent.right
        anchors.margins: 12
        visible: !root.empty
        radius: Theme.radiusMedium
        color: Theme.hudBackground
        border.width: 1
        border.color: Theme.lineStrong
        implicitWidth: hudRow.implicitWidth + 8
        implicitHeight: hudRow.implicitHeight + 8

        Row {
            id: hudRow
            anchors.centerIn: parent
            spacing: 4

            PushButton {
                id: meshToggle
                compact: true
                subtle: !checked
                iconName: "mesh"
                text: qsTr("Show mesh")
                checkable: true
                checked: true
                visible: root.geometry.meshFile !== ""
                ToolTip.visible: hovered
                ToolTip.delay: 600
                ToolTip.text: qsTr("Toggle the surface mesh overlay on top of the CAD geometry.")
            }

            Rectangle {
                visible: meshToggle.visible
                anchors.verticalCenter: parent.verticalCenter
                width: 1
                height: 16
                color: Theme.line
            }

            PushButton {
                compact: true
                subtle: true
                iconName: "fit"
                text: qsTr("Fit")
                ToolTip.visible: hovered
                ToolTip.delay: 600
                ToolTip.text: qsTr("Show the whole part (or double-click it). Click: select face. Drag: rotate. Right button: move. Wheel: zoom.")
                onClicked: view.fit()
            }

            PushButton {
                compact: true
                subtle: true
                iconName: "reset"
                text: qsTr("Reset view")
                onClicked: view.lookFromCorner()
            }
        }
    }
}
