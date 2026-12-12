// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls
import ".." as Ui

Button {
    id: control
    readonly property QtObject theme: Ui.Theme
    property string iconName: ""
    property string tooltip: ""
    property bool primary: false
    property bool selected: false
    property int textAlignment: Text.AlignHCenter
    implicitHeight: primary ? 32 : theme.controlHeight
    implicitWidth: iconName !== "" && text === "" ? 30 : Math.max(52, labelRow.naturalWidth + 20)
    leftPadding: text === "" ? 7 : 10; rightPadding: text === "" ? 7 : 10; topPadding: 0; bottomPadding: 0
    hoverEnabled: true
    opacity: enabled ? 1 : 0.45
    Behavior on opacity { enabled: theme.animationsEnabled; NumberAnimation { duration: theme.motionDuration } }
    Accessible.name: text !== "" ? text : tooltip
    ToolTip.visible: hovered && (tooltip !== "" || buttonLabel.truncated)
    ToolTip.delay: 500
    ToolTip.text: tooltip !== "" ? tooltip : text
    background: Rectangle {
        radius: theme.smallRadius
        color: control.primary ? (control.down ? theme.actionPressed : (control.hovered ? theme.actionHover : theme.actionBackground))
               : control.selected ? theme.selectedSurface
               : (control.down || control.hovered ? theme.surfaceHover : (control.flat ? "transparent" : theme.controlBackground))
        border.width: control.visualFocus ? 2 : (control.primary || (control.flat && !control.selected) ? 0 : 1)
        border.color: control.visualFocus ? theme.focusColor : (control.selected ? theme.selectedBorder : theme.controlBorder)
    
        Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
        Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
    }
    contentItem: Item {
        implicitWidth: labelRow.naturalWidth
        Row {
            id: labelRow
            readonly property real naturalWidth: (control.iconName !== "" ? (control.text !== "" ? 24 : 16) : 0) + buttonLabel.implicitWidth
            width: Math.min(naturalWidth, parent.width)
            anchors.verticalCenter: parent.verticalCenter
            x: control.textAlignment === Text.AlignLeft ? 0 : (parent.width - width) / 2
            spacing: 8
            DesignIcon {
                id: buttonIcon
                anchors.verticalCenter: parent.verticalCenter
                visible: control.iconName !== ""
                name: control.iconName
                color: control.primary ? theme.actionForeground : theme.textPrimary
            
                Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
            }
            Text {
                id: buttonLabel
                width: Math.max(0, labelRow.width - (control.iconName !== "" ? 24 : 0))
                elide: Text.ElideRight
                visible: control.text !== ""
                text: control.text
                font.family: theme.fontFamily; font.pixelSize: theme.bodySize
                font.weight: control.primary || control.selected ? Font.DemiBold : Font.Normal
                color: control.primary ? theme.actionForeground : theme.textPrimary
            
                Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
            }
        }
    }
}

