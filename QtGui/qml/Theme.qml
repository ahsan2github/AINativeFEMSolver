pragma Singleton
import QtQuick

// Modern dual-mode design system. Automatically follows the OS light/dark color scheme in real time.
QtObject {
    id: root

    readonly property SystemPalette system: SystemPalette { colorGroup: SystemPalette.Active }
    readonly property bool dark: system.window.hslLightness < 0.5

    // Layered neutral surfaces (canvas < strip < panel < surface < elevated)
    readonly property color window: dark ? "#0F1117" : "#F8FAFC"          // 3D viewport canvas & app backdrop
    readonly property color panel: dark ? "#161922" : "#FFFFFF"           // side panels, header, drawer, chat bar
    readonly property color surface: dark ? "#1C202B" : "#FFFFFF"         // cards, inputs, secondary buttons
    readonly property color surfaceElevated: dark ? "#222735" : "#FFFFFF" // popups, floating HUD toolbars
    readonly property color strip: dark ? "#12151D" : "#F1F5F9"           // command ribbon, status bar, subtle fills
    readonly property color raised: dark ? "#252B3B" : "#E2E8F0"          // subtle emphasis, table headers, active rows
    readonly property color hover: dark ? "#232838" : "#F1F5F9"           // hover highlight
    readonly property color pressed: dark ? "#2C3346" : "#E2E8F0"         // pressed highlight

    // Hairline borders & dividers
    readonly property color line: dark ? "#262C3C" : "#E2E8F0"
    readonly property color lineStrong: dark ? "#384158" : "#CBD5E1"

    // Typography colors
    readonly property color text: dark ? "#F1F5F9" : "#0F172A"
    readonly property color dim: dark ? "#94A3B8" : "#64748B"
    readonly property color disabled: dark ? "#5A657A" : "#94A3B8"

    // Engineering blue accent & selection
    readonly property color highlight: dark ? "#3B82F6" : "#2563EB"
    readonly property color accent: dark ? "#60A5FA" : "#2563EB"
    readonly property color accentHover: dark ? "#60A5FA" : "#1D4ED8"
    readonly property color accentPressed: dark ? "#2563EB" : "#1E40AF"
    readonly property color accentSoft: dark ? Qt.rgba(59 / 255, 130 / 255, 246 / 255, 0.16) : "#EFF6FF"
    readonly property color accentBorder: dark ? Qt.rgba(96 / 255, 165 / 255, 250 / 255, 0.42) : "#BFDBFE"
    readonly property color highlightedText: "#FFFFFF"
    readonly property color question: dark ? "#17233B" : "#EFF6FF"

    // Semantic status colors
    readonly property color good: dark ? "#34D399" : "#059669"
    readonly property color goodSoft: dark ? Qt.rgba(16 / 255, 185 / 255, 129 / 255, 0.14) : "#ECFDF5"
    readonly property color bad: dark ? "#F87171" : "#DC2626"
    readonly property color badSoft: dark ? Qt.rgba(248 / 255, 113 / 255, 113 / 255, 0.14) : "#FEF2F2"
    readonly property color warn: dark ? "#FBBF24" : "#D97706"
    readonly property color warnSoft: dark ? Qt.rgba(251 / 255, 191 / 255, 36 / 255, 0.14) : "#FFFBEB"

    // 3D viewport edges & drawer handle accent
    readonly property color edges: dark ? "#94A3B8" : "#334155"
    readonly property color arrow: dark ? "#94A3B8" : "#475569"
    readonly property color arrowHovered: accent

    // Floating HUD backdrop
    readonly property color hudBackground: dark ? Qt.rgba(22 / 255, 25 / 255, 34 / 255, 0.88) : Qt.rgba(1, 1, 1, 0.92)

    // Typography scale & families
    readonly property string fontFamily: "Segoe UI"
    readonly property string monoFamily: "Cascadia Mono"
    readonly property int micro: 11
    readonly property int small: 12
    readonly property int normal: 13
    readonly property int subheading: 14
    readonly property int heading: 17

    // Consistent corner radii
    readonly property int radiusSmall: 6
    readonly property int radiusMedium: 8
    readonly property int radiusLarge: 10
    readonly property int radiusPill: 999

    function mix(from: color, to: color, amount: real): color {
        return Qt.rgba(from.r + (to.r - from.r) * amount, from.g + (to.g - from.g) * amount,
                       from.b + (to.b - from.b) * amount, 1);
    }
}
