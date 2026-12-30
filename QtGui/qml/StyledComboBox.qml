pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls

// Modern dropdown selector with vector chevron and clean rounded floating popup menu.
ComboBox {
    id: root

    property bool hasError: false

    implicitHeight: 34
    leftPadding: 10
    rightPadding: 30
    font.pixelSize: Theme.normal
    hoverEnabled: true

    contentItem: Text {
        leftPadding: 0
        rightPadding: 0
        text: root.displayText
        font: root.font
        color: !root.enabled ? Theme.disabled
             : root.currentIndex < 0 ? Theme.disabled : Theme.text
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }

    indicator: IconGlyph {
        x: root.width - width - 10
        y: (root.height - height) / 2
        width: 14
        height: 14
        name: "chevron-down"
        color: root.enabled ? Theme.dim : Theme.disabled
    }

    background: Rectangle {
        radius: Theme.radiusSmall
        color: !root.enabled ? Theme.strip : root.hovered ? Theme.hover : Theme.surface
        border.width: root.activeFocus || root.popup.visible ? 1.5 : 1
        border.color: root.hasError ? Theme.bad
                    : (root.activeFocus || root.popup.visible) ? Theme.accent
                    : root.hovered && root.enabled ? Theme.lineStrong
                    : Theme.line

        Behavior on border.color { ColorAnimation { duration: 110 } }
        Behavior on color { ColorAnimation { duration: 110 } }
    }

    delegate: ItemDelegate {
        id: itemDelegate

        required property int index
        required property var modelData

        width: ListView.view ? ListView.view.width : root.width - 8
        implicitHeight: 32
        highlighted: root.highlightedIndex === index
        hoverEnabled: true

        contentItem: Text {
            text: root.textRole && typeof itemDelegate.modelData === "object" && itemDelegate.modelData !== null
                  ? String(itemDelegate.modelData[root.textRole] ?? "")
                  : String(itemDelegate.modelData ?? "")
            color: itemDelegate.highlighted ? Theme.accent : Theme.text
            font.pixelSize: Theme.normal
            font.weight: root.currentIndex === itemDelegate.index ? Font.DemiBold : Font.Normal
            elide: Text.ElideRight
            verticalAlignment: Text.AlignVCenter
        }

        background: Rectangle {
            radius: Theme.radiusSmall - 2
            color: itemDelegate.highlighted ? Theme.accentSoft : itemDelegate.hovered ? Theme.hover : "transparent"
        }
    }

    popup: Popup {
        y: root.height + 4
        width: root.width
        implicitHeight: Math.min(contentItem.implicitHeight + 8, 280)
        padding: 4

        contentItem: ListView {
            clip: true
            implicitHeight: contentHeight
            model: root.popup.visible ? root.delegateModel : null
            currentIndex: root.highlightedIndex
            spacing: 2
            ScrollBar.vertical: OutputScrollBar {}
        }

        background: Rectangle {
            radius: Theme.radiusMedium
            color: Theme.surfaceElevated
            border.width: 1
            border.color: Theme.lineStrong
        }
    }
}
