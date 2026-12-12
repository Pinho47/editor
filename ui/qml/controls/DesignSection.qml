// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ".." as Ui

Item {
    id: root
    readonly property QtObject theme: Ui.Theme
    property string title: ""
    property string helpText: ""
    property bool expanded: true
    default property alias contentData: body.data
    implicitHeight: structure.implicitHeight
    readonly property Item structure: ColumnLayout {
        parent: root
        width: root.width
        spacing: 16
        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: theme.border 
            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
        }
        Button {
            id: toggle
            Layout.fillWidth: true; implicitHeight: 28; padding: 0
            Accessible.name: root.title
            hoverEnabled: true
            ToolTip.visible: hovered && root.helpText !== ""
            ToolTip.text: root.helpText
            ToolTip.delay: 500
            onClicked: root.expanded = !root.expanded
            background: Rectangle {
                radius: theme.smallRadius
                color: toggle.hovered ? theme.surfaceHover : "transparent"
                border.width: toggle.visualFocus ? 2 : 0
                border.color: theme.focusColor
            
                Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
            }
            contentItem: RowLayout {
                Text { Layout.fillWidth: true; text: root.title; color: theme.textPrimary; font.family: theme.fontFamily; font.pixelSize: theme.titleSize; font.weight: Font.DemiBold
                    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                }
                DesignIcon { name: root.expanded ? "down" : "right"; color: theme.textSecondary 
                    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                }
            }
        }
        ColumnLayout { id: body; Layout.fillWidth: true; Layout.minimumWidth: 0; visible: root.expanded || opacity > 0; clip: true; spacing: 16
            opacity: root.expanded ? 1 : 0
            Layout.maximumHeight: root.expanded ? implicitHeight : 0
            Behavior on opacity { NumberAnimation { duration: theme.motionDuration } }
            Behavior on Layout.maximumHeight { NumberAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } } }
    }
}
