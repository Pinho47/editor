// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls
import ".." as Ui

Slider {
    id: control
    readonly property QtObject theme: Ui.Theme
    hoverEnabled: true
    implicitWidth: 140; implicitHeight: 28
    leftPadding: 7; rightPadding: 7
    onPressedChanged: {
        if (typeof projectVm === "undefined" || !projectVm) return;
        if (pressed) projectVm.beginPropertyGesture(); else projectVm.endPropertyGesture();
    }
    background: Rectangle {
        x: control.leftPadding; y: (control.height - height) / 2
        width: control.availableWidth; height: 4; radius: 2
        color: theme.controlBorder
        Rectangle { width: control.visualPosition * parent.width; height: parent.height; radius: 2; color: theme.textPrimary 
            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
        }
    
        Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
    }
    handle: Rectangle {
        x: control.leftPadding + control.visualPosition * (control.availableWidth - width)
        y: (control.height - height) / 2
        width: 14; height: 14; radius: 7
        color: control.hovered && !control.pressed ? theme.textSecondary : theme.textPrimary
        scale: control.pressed ? 1.12 : 1
        Behavior on scale { NumberAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
        border.width: control.visualFocus ? 2 : 1
        border.color: control.visualFocus ? theme.focusColor : theme.panelBackground
    
        Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
        Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
    }
}
