import QtQuick
import QtQuick.Controls

// Modern text input with crisp hairline border, accent focus ring, and error state.
TextField {
    id: root

    property bool hasError: false

    implicitHeight: 34
    leftPadding: 10
    rightPadding: 10
    topPadding: 6
    bottomPadding: 6
    color: enabled ? Theme.text : Theme.disabled
    placeholderTextColor: Theme.disabled
    selectionColor: Theme.highlight
    selectedTextColor: Theme.highlightedText
    verticalAlignment: TextInput.AlignVCenter
    font.pixelSize: Theme.normal
    hoverEnabled: true

    background: Rectangle {
        radius: Theme.radiusSmall
        color: root.enabled ? Theme.surface : Theme.strip
        border.width: root.activeFocus ? 1.5 : 1
        border.color: root.hasError ? Theme.bad
                    : root.activeFocus ? Theme.accent
                    : root.hovered && root.enabled ? Theme.lineStrong
                    : Theme.line

        Behavior on border.color { ColorAnimation { duration: 110 } }
    }
}
