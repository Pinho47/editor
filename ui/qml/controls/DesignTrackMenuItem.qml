// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ".." as Ui

MenuItem {
    id: entry
    readonly property QtObject theme: Ui.Theme
    property string iconName: ""
    hoverEnabled: true
    indicator: Item {}
    implicitHeight: 34
    leftPadding: 10
    rightPadding: 10
    contentItem: RowLayout {
        spacing: 12
        DesignIcon { name: entry.checkable && entry.checked ? "check" : entry.iconName; color: theme.textSecondary 
            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
        }
        Text {
            Layout.fillWidth: true
            text: entry.text
            color: entry.enabled ? theme.textPrimary : theme.textMuted
            font.family: theme.fontFamily
            font.pixelSize: 11
        
            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
        }
    }
    background: Rectangle {
        radius: 5
        color: entry.enabled && (entry.hovered || entry.highlighted) ? theme.surfaceHover : "transparent"
        border.width: entry.activeFocus ? 1 : 0
        border.color: theme.focusColor
    
        Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
        Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
    }
}
