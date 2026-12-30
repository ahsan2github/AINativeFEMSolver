pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Visual surface definition: click face(s) in the 3D view and give the surface a name.
// Lists all currently defined surfaces in a table below. Optional manual geometric selection stays available for loaded meshes.
ColumnLayout {
    id: root

    required property CommandsViewModel commands
    required property GeometryViewModel geometry
    property bool manualMode: false

    readonly property string nameError: commands.errors["name"] ?? ""
    readonly property string facesError: commands.errors["cad_faces"] ?? ""
    readonly property int faceCount: geometry.selectedFaces.length

    function faceSummary(): string {
        if (faceCount === 0)
            return qsTr("No faces selected yet. Click faces on the 3D model.");
        const ids = geometry.selectedFaces.map(face => "#" + face).join(", ");
        return faceCount === 1
            ? qsTr("1 face selected: %1").arg(ids)
            : qsTr("%1 faces selected: %2").arg(faceCount).arg(ids);
    }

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
            visible: !root.manualMode
            Layout.preferredWidth: 110
            text: root.commands.cancellable ? qsTr("Cancel") : root.commands.busy ? qsTr("Working...") : qsTr("Run")
            enabled: root.commands.cancellable || (!root.commands.busy && root.geometry.hasCadFaces)
            highlighted: !root.commands.busy && root.geometry.hasCadFaces
            onClicked: root.commands.cancellable
                ? root.commands.cancel()
                : root.commands.defineCadSurface(nameField.text, root.geometry.selectedFaces)
        }
    }

    ScrollView {
        id: scroll
        visible: !root.manualMode
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.topMargin: 10
        contentWidth: availableWidth
        clip: true

        ColumnLayout {
            x: 20
            width: Math.min(scroll.availableWidth - 40, 720)
            spacing: 14

            Text {
                Layout.fillWidth: true
                text: root.geometry.hasCadFaces
                    ? qsTr("Click one or more faces on the 3D part to select them (click again to deselect), then enter a name. Works before or after meshing.")
                    : root.geometry.file === ""
                        ? qsTr("Import a CAD file first to pick surfaces visually in the 3D view.")
                        : qsTr("Visual face picking requires imported CAD geometry. For a loaded mesh file, use manual selection below.")
                color: Theme.dim
                wrapMode: Text.WordWrap
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 4
                enabled: root.geometry.hasCadFaces

                Text {
                    text: qsTr("Surface name *")
                    color: Theme.text
                }
                TextField {
                    id: nameField
                    Layout.fillWidth: true
                    placeholderText: qsTr("e.g. heater_pad")
                    Accessible.name: qsTr("Surface name")
                    onAccepted: {
                        if (!root.commands.busy && root.geometry.hasCadFaces)
                            root.commands.defineCadSurface(text, root.geometry.selectedFaces);
                    }
                }
                Text {
                    Layout.fillWidth: true
                    text: root.nameError !== "" ? root.nameError : qsTr("Lowercase letters, digits and underscores (e.g. cold_plate).")
                    color: root.nameError !== "" ? Theme.bad : Theme.dim
                    font.pixelSize: Theme.small
                    wrapMode: Text.WordWrap
                }
            }

            Rectangle {
                Layout.fillWidth: true
                implicitHeight: selectionRow.implicitHeight + 16
                radius: 4
                color: Theme.window
                border.color: root.facesError !== "" ? Theme.bad : Theme.line
                visible: root.geometry.hasCadFaces

                RowLayout {
                    id: selectionRow
                    anchors.fill: parent
                    anchors.margins: 8
                    spacing: 10

                    Text {
                        Layout.fillWidth: true
                        text: root.faceSummary()
                        color: root.faceCount > 0 ? Theme.text : Theme.dim
                        wrapMode: Text.WordWrap
                    }
                    PushButton {
                        text: qsTr("Clear")
                        enabled: root.faceCount > 0
                        onClicked: root.geometry.clearSelection()
                    }
                }
            }

            Text {
                Layout.fillWidth: true
                visible: root.facesError !== ""
                text: root.facesError
                color: Theme.bad
                font.pixelSize: Theme.small
                wrapMode: Text.WordWrap
            }

            PushButton {
                flat: true
                text: qsTr("Manual selection (box, plane, normal)...")
                onClicked: root.manualMode = true
            }

            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 1
                color: Theme.line
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 6

                Text {
                    text: qsTr("Defined surfaces (%1)").arg(root.commands.definedSurfaces.length)
                    color: Theme.text
                    font.bold: true
                }

                Rectangle {
                    objectName: "definedSurfacesTable"
                    Layout.fillWidth: true
                    implicitHeight: tableColumn.implicitHeight
                    radius: 4
                    color: Theme.window
                    border.color: Theme.line
                    clip: true

                    ColumnLayout {
                        id: tableColumn
                        width: parent.width
                        spacing: 0

                        // Header row
                        Rectangle {
                            Layout.fillWidth: true
                            implicitHeight: 28
                            color: Theme.raised

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 10
                                anchors.rightMargin: 10
                                spacing: 8

                                Text {
                                    Layout.fillWidth: true
                                    text: qsTr("Name")
                                    color: Theme.text
                                    font.pixelSize: Theme.small
                                    font.bold: true
                                }
                                Text {
                                    Layout.preferredWidth: 52
                                    horizontalAlignment: Text.AlignRight
                                    text: qsTr("Faces")
                                    color: Theme.text
                                    font.pixelSize: Theme.small
                                    font.bold: true
                                }
                                Text {
                                    Layout.preferredWidth: 88
                                    horizontalAlignment: Text.AlignRight
                                    text: qsTr("Area (m²)")
                                    color: Theme.text
                                    font.pixelSize: Theme.small
                                    font.bold: true
                                }
                            }
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            implicitHeight: 1
                            color: Theme.line
                        }

                        Text {
                            Layout.fillWidth: true
                            Layout.margins: 10
                            visible: root.commands.definedSurfaces.length === 0
                            text: qsTr("No surfaces defined yet.")
                            color: Theme.dim
                            font.pixelSize: Theme.small
                        }

                        Repeater {
                            model: root.commands.definedSurfaces

                            Rectangle {
                                id: surfaceRow

                                required property int index
                                required property var modelData

                                Layout.fillWidth: true
                                implicitHeight: rowContent.implicitHeight + 10
                                color: index % 2 === 1 ? Theme.strip : Theme.window

                                RowLayout {
                                    id: rowContent
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.verticalCenter: parent.verticalCenter
                                    anchors.leftMargin: 10
                                    anchors.rightMargin: 10
                                    spacing: 8

                                    Text {
                                        Layout.fillWidth: true
                                        elide: Text.ElideRight
                                        text: surfaceRow.modelData.aliases !== ""
                                            ? surfaceRow.modelData.name + " (" + surfaceRow.modelData.aliases + ")"
                                            : surfaceRow.modelData.name
                                        color: Theme.text
                                        font.pixelSize: Theme.small
                                    }
                                    Text {
                                        Layout.preferredWidth: 52
                                        horizontalAlignment: Text.AlignRight
                                        text: surfaceRow.modelData.faces
                                        color: Theme.dim
                                        font.pixelSize: Theme.small
                                    }
                                    Text {
                                        Layout.preferredWidth: 88
                                        horizontalAlignment: Text.AlignRight
                                        elide: Text.ElideRight
                                        text: surfaceRow.modelData.area
                                        color: surfaceRow.modelData.pending ? Theme.accent : Theme.dim
                                        font.pixelSize: Theme.small
                                    }
                                }

                                HoverHandler { id: rowHover }
                                ToolTip.visible: rowHover.hovered && surfaceRow.modelData.description !== ""
                                ToolTip.delay: 500
                                ToolTip.text: surfaceRow.modelData.description
                            }
                        }
                    }
                }
            }

            Item { implicitHeight: 10 }
        }
    }

    ColumnLayout {
        visible: root.manualMode
        Layout.fillWidth: true
        Layout.fillHeight: true
        spacing: 0

        PushButton {
            Layout.leftMargin: 20
            Layout.topMargin: 8
            flat: true
            text: qsTr("← Back to visual face selection")
            onClicked: root.manualMode = false
        }
        CommandForm {
            Layout.fillWidth: true
            Layout.fillHeight: true
            commands: root.commands
        }
    }

    Connections {
        target: root.commands
        function onCadSurfaceDefined() {
            nameField.text = "";
            root.geometry.clearSelection();
        }
    }
}
