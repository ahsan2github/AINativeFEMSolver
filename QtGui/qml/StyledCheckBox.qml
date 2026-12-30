import QtQuick
import QtQuick.Controls

// Modern rounded checkbox with smooth accent fill and crisp checkmark.
CheckBox {
    id: root

    spacing: 10
    hoverEnabled: true
    font.pixelSize: Theme.normal

    indicator: Rectangle {
        implicitWidth: 18
        implicitHeight: 18
        x: root.leftPadding
        y: (root.height - height) / 2
        radius: 5
        color: root.checked ? Theme.highlight : (root.hovered && root.enabled ? Theme.hover : Theme.surface)
        border.width: root.visualFocus ? 2 : 1
        border.color: root.visualFocus ? Theme.accent
                    : root.checked ? Theme.highlight
                    : root.hovered && root.enabled ? Theme.lineStrong
                    : Theme.lineStrong
        opacity: root.enabled ? 1.0 : 0.45

        Behavior on color { ColorAnimation { duration: 110 } }

        IconGlyph {
            anchors.centerIn: parent
            width: 12
            height: 12
            visible: root.checked
            name: "check"
            color: Theme.highlightedText
            strokeWidth: 2.0
        }
    }

    contentItem: Text {
        leftPadding: root.indicator.width + root.spacing
        text: root.text
        font: root.font
        color: root.enabled ? Theme.text : Theme.disabled
        verticalAlignment: Text.AlignVCenter
        wrapMode: Text.WordWrap
    }
}
