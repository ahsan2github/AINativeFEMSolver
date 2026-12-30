import QtQuick
import QtQuick.Controls

// Modern numeric stepper with clean integrated increment/decrement controls.
SpinBox {
    id: root

    implicitHeight: 34
    implicitWidth: 164
    font.pixelSize: Theme.normal
    hoverEnabled: true

    contentItem: TextInput {
        z: 2
        text: root.textFromValue(root.value, root.locale)
        font: root.font
        color: root.enabled ? Theme.text : Theme.disabled
        selectionColor: Theme.highlight
        selectedTextColor: Theme.highlightedText
        horizontalAlignment: Qt.AlignHCenter
        verticalAlignment: Qt.AlignVCenter
        readOnly: !root.editable
        validator: root.validator
        inputMethodHints: Qt.ImhFormattedNumbersOnly
    }

    up.indicator: Rectangle {
        x: root.width - width
        height: root.height
        width: 32
        topRightRadius: Theme.radiusSmall
        bottomRightRadius: Theme.radiusSmall
        color: root.up.pressed ? Theme.pressed : root.up.hovered ? Theme.hover : "transparent"

        Rectangle {
            anchors.left: parent.left
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            anchors.topMargin: 5
            anchors.bottomMargin: 5
            width: 1
            color: Theme.line
        }
        IconGlyph {
            anchors.centerIn: parent
            width: 13
            height: 13
            name: "plus"
            color: root.enabled ? Theme.text : Theme.disabled
        }
    }

    down.indicator: Rectangle {
        x: 0
        height: root.height
        width: 32
        topLeftRadius: Theme.radiusSmall
        bottomLeftRadius: Theme.radiusSmall
        color: root.down.pressed ? Theme.pressed : root.down.hovered ? Theme.hover : "transparent"

        Rectangle {
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            anchors.topMargin: 5
            anchors.bottomMargin: 5
            width: 1
            color: Theme.line
        }
        IconGlyph {
            anchors.centerIn: parent
            width: 13
            height: 13
            name: "minus"
            color: root.enabled ? Theme.text : Theme.disabled
        }
    }

    background: Rectangle {
        radius: Theme.radiusSmall
        color: root.enabled ? Theme.surface : Theme.strip
        border.width: root.activeFocus ? 1.5 : 1
        border.color: root.activeFocus ? Theme.accent : root.hovered && root.enabled ? Theme.lineStrong : Theme.line
        Behavior on border.color { ColorAnimation { duration: 110 } }
    }
}
