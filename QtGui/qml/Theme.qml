pragma Singleton
import QtQuick

// The colours of the operating system. They change with it, also while the program runs (light, dark, high contrast).
QtObject {
    id: root

    readonly property SystemPalette system: SystemPalette { colorGroup: SystemPalette.Active }
    readonly property bool dark: system.window.hslLightness < 0.5

    readonly property color window: system.base         // the part view, input fields
    readonly property color panel: system.window
    readonly property color strip: mix(panel, text, 0.05)
    readonly property color raised: mix(panel, text, 0.11)
    readonly property color line: mix(panel, text, 0.2)
    readonly property color text: system.windowText
    readonly property color dim: mix(panel, text, 0.68)
    readonly property color disabled: mix(panel, text, 0.5)
    readonly property color highlight: system.highlight
    readonly property color highlightedText: system.highlightedText
    readonly property color question: mix(panel, highlight, 0.25)
    // Not in the system palette: readable on the panel in both schemes.
    readonly property color accent: dark ? "#8fb3ff" : "#1f56b5"
    readonly property color good: dark ? "#7fd1a0" : "#1a6e3c"
    readonly property color bad: dark ? "#ff9a8f" : "#b3261e"
    readonly property color arrow: "#6aa84f"
    readonly property color arrowHovered: dark ? "#8fd672" : "#4c8a32"
    readonly property int small: 12
    readonly property int normal: 13
    readonly property int heading: 18

    function mix(from: color, to: color, amount: real): color {
        return Qt.rgba(from.r + (to.r - from.r) * amount, from.g + (to.g - from.g) * amount,
                       from.b + (to.b - from.b) * amount, 1);
    }
}
