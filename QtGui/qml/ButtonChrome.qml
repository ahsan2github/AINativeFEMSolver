import QtQuick

// Clean flat-depth modern button chrome with smooth hover/press transitions and keyboard focus ring.
Item {
    id: root

    property bool active: false         // primary / highlighted / selected state
    property bool subtle: false         // borderless ghost style until hovered or active
    property bool danger: false         // destructive / stop action accent
    property bool hovered: false
    property bool pressed: false
    property bool focused: false
    property bool enabledState: true
    property real radius: Theme.radiusSmall

    readonly property color fillColor: {
        if (danger) {
            if (pressed && enabledState) return Theme.mix(Theme.bad, "#000000", 0.16);
            if (hovered && enabledState) return Theme.mix(Theme.bad, Theme.dark ? "#ffffff" : "#000000", 0.10);
            return Theme.bad;
        }
        if (active) {
            if (pressed && enabledState) return Theme.accentPressed;
            if (hovered && enabledState) return Theme.accentHover;
            return Theme.highlight;
        }
        if (subtle) {
            if (pressed && enabledState) return Theme.pressed;
            if (hovered && enabledState) return Theme.hover;
            return "transparent";
        }
        if (pressed && enabledState) return Theme.pressed;
        if (hovered && enabledState) return Theme.hover;
        return Theme.surface;
    }

    readonly property color strokeColor: {
        if (focused && enabledState) return Theme.accent;
        if (danger) return "transparent";
        if (active) return "transparent";
        if (subtle) return hovered && enabledState ? Theme.line : "transparent";
        return hovered && enabledState ? Theme.lineStrong : Theme.line;
    }

    opacity: enabledState ? 1.0 : 0.45

    Rectangle {
        anchors.fill: parent
        radius: root.radius
        color: root.fillColor
        border.width: root.focused && root.enabledState ? 2 : 1
        border.color: root.strokeColor

        Behavior on color { ColorAnimation { duration: 110; easing.type: Easing.OutQuad } }
        Behavior on border.color { ColorAnimation { duration: 110; easing.type: Easing.OutQuad } }
    }
}
