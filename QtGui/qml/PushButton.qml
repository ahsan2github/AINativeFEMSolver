import QtQuick
import QtQuick.Controls

// Modern flat-depth push button supporting primary, secondary, checkable, ghost (flat), and danger states.
Button {
    id: root

    property bool danger: false
    property bool compact: false
    property bool subtle: false
    property string iconName: ""
    readonly property bool isPrimary: highlighted || (checkable && checked)

    leftPadding: compact ? 10 : 14
    rightPadding: compact ? 10 : 14
    topPadding: compact ? 4 : 6
    bottomPadding: compact ? 4 : 6
    hoverEnabled: true

    contentItem: Item {
        implicitWidth: contentRow.implicitWidth
        implicitHeight: contentRow.implicitHeight

        Row {
            id: contentRow
            anchors.centerIn: parent
            spacing: 6

            IconGlyph {
                visible: root.iconName !== ""
                width: 14
                height: 14
                anchors.verticalCenter: parent.verticalCenter
                name: root.iconName
                color: !root.enabled ? Theme.disabled
                     : (root.isPrimary || root.danger) ? Theme.highlightedText
                     : root.flat ? Theme.accent : Theme.text
            }
            Text {
                visible: root.text !== ""
                anchors.verticalCenter: parent.verticalCenter
                text: root.text
                font.family: root.font.family
                font.pixelSize: root.font.pixelSize
                font.weight: (root.isPrimary || root.danger) ? Font.DemiBold : Font.Medium
                color: !root.enabled ? Theme.disabled
                     : (root.isPrimary || root.danger) ? Theme.highlightedText
                     : root.flat ? Theme.accent : Theme.text
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideRight
            }
        }
    }

    background: Item {
        implicitWidth: root.compact ? 44 : 68
        implicitHeight: root.compact ? 26 : 32

        ButtonChrome {
            anchors.fill: parent
            active: root.isPrimary
            subtle: root.flat || root.subtle
            danger: root.danger
            hovered: root.hovered
            pressed: root.down
            focused: root.visualFocus
            enabledState: root.enabled
            radius: Theme.radiusSmall
        }
    }
}
