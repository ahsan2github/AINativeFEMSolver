pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Visual surface definition: click face(s) in the 3D view and give the surface a name.
// Lists all currently defined surfaces in a clean table below. Optional manual geometric selection stays available for loaded meshes.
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

    // Panel header
    Rectangle {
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
                visible: !root.manualMode
                Layout.preferredWidth: 100
                text: root.commands.cancellable ? qsTr("Cancel") : root.commands.busy ? qsTr("Working...") : qsTr("Apply")
                enabled: root.commands.cancellable || (!root.commands.busy && root.geometry.hasCadFaces)
                highlighted: !root.commands.busy && root.geometry.hasCadFaces
                danger: root.commands.cancellable
                onClicked: root.commands.cancellable
                    ? root.commands.cancel()
                    : root.commands.defineCadSurface(nameField.text, root.geometry.selectedFaces)
            }
            PushButton {
                visible: root.manualMode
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
        visible: !root.manualMode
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
                text: root.geometry.hasCadFaces
                    ? qsTr("Click one or more faces on the 3D part to select them (click again to deselect), then enter a name. Works before or after meshing.")
                    : root.geometry.file === ""
                        ? qsTr("Import a CAD file first to pick surfaces visually in the 3D view.")
                        : qsTr("Visual face picking requires imported CAD geometry. For a loaded mesh file, use manual selection below.")
                color: Theme.dim
                font.pixelSize: Theme.small
                lineHeight: 1.35
                wrapMode: Text.WordWrap
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 5
                enabled: root.geometry.hasCadFaces

                Row {
                    spacing: 2
                    Text {
                        text: qsTr("Surface name")
                        color: Theme.text
                        font.pixelSize: Theme.normal
                        font.weight: Font.Medium
                    }
                    Text {
                        text: "*"
                        color: Theme.accent
                        font.pixelSize: Theme.normal
                        font.weight: Font.Bold
                    }
                }

                StyledTextField {
                    id: nameField
                    Layout.fillWidth: true
                    hasError: root.nameError !== ""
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
                    font.pixelSize: Theme.micro
                    wrapMode: Text.WordWrap
                }
            }

            // Selected faces pill banner
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: selectionRow.implicitHeight + 18
                radius: Theme.radiusMedium
                color: root.facesError !== "" ? Theme.badSoft
                     : root.faceCount > 0 ? Theme.accentSoft : Theme.strip
                border.width: 1
                border.color: root.facesError !== "" ? Theme.bad
                            : root.faceCount > 0 ? Theme.accentBorder : Theme.line
                visible: root.geometry.hasCadFaces

                RowLayout {
                    id: selectionRow
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    anchors.rightMargin: 10
                    anchors.topMargin: 9
                    anchors.bottomMargin: 9
                    spacing: 10

                    Text {
                        Layout.fillWidth: true
                        text: root.faceSummary()
                        color: root.faceCount > 0 ? Theme.text : Theme.dim
                        font.pixelSize: Theme.small
                        font.weight: root.faceCount > 0 ? Font.Medium : Font.Normal
                        wrapMode: Text.WordWrap
                    }
                    PushButton {
                        compact: true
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
                font.pixelSize: Theme.micro
                wrapMode: Text.WordWrap
            }

            PushButton {
                flat: true
                compact: true
                text: qsTr("Manual selection (box, plane, normal)...")
                onClicked: root.manualMode = true
            }

            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 1
                color: Theme.line
            }

            // Defined surfaces section
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 8

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    Text {
                        text: qsTr("Defined surfaces")
                        color: Theme.text
                        font.pixelSize: Theme.normal
                        font.weight: Font.DemiBold
                    }
                    Rectangle {
                        radius: Theme.radiusPill
                        color: Theme.strip
                        border.width: 1
                        border.color: Theme.line
                        implicitWidth: countBadge.implicitWidth + 12
                        implicitHeight: 20

                        Text {
                            id: countBadge
                            anchors.centerIn: parent
                            text: String(root.commands.definedSurfaces.length)
                            color: Theme.dim
                            font.pixelSize: Theme.micro
                            font.weight: Font.DemiBold
                        }
                    }
                }

                Rectangle {
                    objectName: "definedSurfacesTable"
                    Layout.fillWidth: true
                    implicitHeight: tableColumn.implicitHeight
                    radius: Theme.radiusMedium
                    color: Theme.surface
                    border.width: 1
                    border.color: Theme.line
                    clip: true

                    ColumnLayout {
                        id: tableColumn
                        width: parent.width
                        spacing: 0

                        // Table header
                        Rectangle {
                            Layout.fillWidth: true
                            implicitHeight: 30
                            color: Theme.strip

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 12
                                anchors.rightMargin: 12
                                spacing: 8

                                Text {
                                    Layout.fillWidth: true
                                    text: qsTr("NAME")
                                    color: Theme.dim
                                    font.pixelSize: 10
                                    font.weight: Font.DemiBold
                                    font.letterSpacing: 0.6
                                }
                                Text {
                                    Layout.preferredWidth: 52
                                    horizontalAlignment: Text.AlignRight
                                    text: qsTr("FACES")
                                    color: Theme.dim
                                    font.pixelSize: 10
                                    font.weight: Font.DemiBold
                                    font.letterSpacing: 0.6
                                }
                                Text {
                                    Layout.preferredWidth: 94
                                    horizontalAlignment: Text.AlignRight
                                    text: qsTr("AREA (m²)")
                                    color: Theme.dim
                                    font.pixelSize: 10
                                    font.weight: Font.DemiBold
                                    font.letterSpacing: 0.6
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
                            Layout.margins: 14
                            visible: root.commands.definedSurfaces.length === 0
                            horizontalAlignment: Text.AlignHCenter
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
                                implicitHeight: rowContent.implicitHeight + 14
                                color: rowHover.hovered ? Theme.hover : (index % 2 === 1 ? Theme.strip : Theme.surface)

                                Rectangle {
                                    visible: surfaceRow.index > 0
                                    anchors.top: parent.top
                                    width: parent.width
                                    height: 1
                                    color: Theme.line
                                    opacity: 0.6
                                }

                                RowLayout {
                                    id: rowContent
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.verticalCenter: parent.verticalCenter
                                    anchors.leftMargin: 12
                                    anchors.rightMargin: 12
                                    spacing: 8

                                    Text {
                                        Layout.fillWidth: true
                                        elide: Text.ElideRight
                                        text: surfaceRow.modelData.aliases !== ""
                                            ? surfaceRow.modelData.name + " (" + surfaceRow.modelData.aliases + ")"
                                            : surfaceRow.modelData.name
                                        color: Theme.text
                                        font.pixelSize: Theme.small
                                        font.weight: Font.Medium
                                    }
                                    Text {
                                        Layout.preferredWidth: 52
                                        horizontalAlignment: Text.AlignRight
                                        text: surfaceRow.modelData.faces
                                        color: Theme.dim
                                        font.family: Theme.monoFamily
                                        font.pixelSize: Theme.micro
                                    }
                                    Text {
                                        Layout.preferredWidth: 94
                                        horizontalAlignment: Text.AlignRight
                                        elide: Text.ElideRight
                                        text: surfaceRow.modelData.area
                                        color: surfaceRow.modelData.pending ? Theme.accent : Theme.dim
                                        font.family: surfaceRow.modelData.pending ? Theme.fontFamily : Theme.monoFamily
                                        font.pixelSize: Theme.micro
                                        font.weight: surfaceRow.modelData.pending ? Font.DemiBold : Font.Normal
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

            Item { implicitHeight: 24 }
        }
    }

    ColumnLayout {
        visible: root.manualMode
        Layout.fillWidth: true
        Layout.fillHeight: true
        spacing: 0

        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 38
            color: Theme.strip

            PushButton {
                anchors.verticalCenter: parent.verticalCenter
                anchors.left: parent.left
                anchors.leftMargin: 14
                flat: true
                compact: true
                text: qsTr("← Back to visual face selection")
                onClicked: root.manualMode = false
            }

            Rectangle {
                anchors.bottom: parent.bottom
                width: parent.width
                height: 1
                color: Theme.line
            }
        }

        CommandForm {
            Layout.fillWidth: true
            Layout.fillHeight: true
            showHeader: false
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
