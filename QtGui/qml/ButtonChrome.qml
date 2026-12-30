import QtQuick

// Tactile 3D button surface with overhead lighting gradient, top specular rim, and a 2 px bottom depth ledge.
Item {
    id: root

    property bool active: false         // primary / highlighted / selected state
    property bool hovered: false
    property bool pressed: false
    property bool focused: false
    property bool enabledState: true
    property real radius: 6

    readonly property bool depressed: pressed && enabledState
    readonly property color accentTop: Theme.mix(Theme.highlight, "#ffffff", hovered ? 0.28 : 0.18)
    readonly property color accentBottom: Theme.mix(Theme.highlight, "#000000", hovered ? 0.08 : 0.18)
    readonly property color accentBorder: Theme.mix(Theme.highlight, "#000000", 0.28)
    readonly property color accentLedge: Theme.mix(Theme.highlight, "#000000", 0.45)

    readonly property color neutralTop: Theme.dark
        ? Theme.mix(Theme.panel, Theme.text, hovered ? 0.27 : 0.21)
        : Theme.mix(Theme.window, Theme.panel, hovered ? 0.0 : 0.06)
    readonly property color neutralBottom: Theme.dark
        ? Theme.mix(Theme.panel, Theme.text, hovered ? 0.17 : 0.11)
        : Theme.mix(Theme.panel, Theme.text, hovered ? 0.06 : 0.10)
    readonly property color neutralBorder: Theme.dark
        ? Theme.mix(Theme.panel, Theme.text, hovered ? 0.36 : 0.26)
        : Theme.mix(Theme.panel, Theme.text, hovered ? 0.36 : 0.26)
    readonly property color neutralLedge: Theme.dark
        ? Qt.rgba(0, 0, 0, 0.72)
        : Theme.mix(Theme.panel, Theme.text, 0.36)

    readonly property color topColor: active ? accentTop : neutralTop
    readonly property color bottomColor: active ? accentBottom : neutralBottom

    opacity: enabledState ? 1.0 : 0.5

    // Bottom 3D ledge / extruded base
    Rectangle {
        visible: !root.depressed && root.enabledState
        anchors.fill: parent
        anchors.topMargin: 2
        radius: root.radius
        color: root.active ? root.accentLedge : root.neutralLedge
    }

    // Main sculpted button face
    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.topMargin: root.depressed ? 2 : 0
        anchors.bottomMargin: root.depressed || !root.enabledState ? 0 : 2
        radius: root.radius
        border.width: root.focused ? 2 : 1
        border.color: root.focused ? Theme.accent : (root.active ? root.accentBorder : root.neutralBorder)

        gradient: Gradient {
            GradientStop { position: 0.0; color: root.depressed ? root.bottomColor : root.topColor }
            GradientStop { position: 1.0; color: root.depressed ? root.topColor : root.bottomColor }
        }

        // Top inner specular highlight for a subtle bevelled 3D sheen
        Rectangle {
            visible: !root.depressed
            x: Math.max(2, root.radius - 1)
            y: 1
            width: Math.max(0, parent.width - 2 * x)
            height: 1
            color: root.active ? Qt.rgba(1, 1, 1, 0.36)
                 : Theme.dark ? Qt.rgba(1, 1, 1, 0.16) : Qt.rgba(1, 1, 1, 0.85)
        }
    }
}
