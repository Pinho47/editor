// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls
import ".." as Ui

TextField {
    id: control
    readonly property QtObject theme: Ui.Theme

    property real value: 0.0
    property real minimum: -10000.0
    property real maximum: 10000.0
    property int decimals: 0
    signal valueEdited(real value)

    implicitWidth: 100
    implicitHeight: theme.controlHeight
    font.family: theme.fontFamily
    font.pixelSize: theme.bodySize
    color: theme.textPrimary
    selectByMouse: true
    hoverEnabled: true
    horizontalAlignment: TextInput.AlignHCenter
    verticalAlignment: TextInput.AlignVCenter
    inputMethodHints: Qt.ImhPreferNumbers
    text: Number(value).toFixed(decimals)
    validator: RegularExpressionValidator {
        regularExpression: control.decimals === 0
            ? /^[+-]?[0-9]*$/
            : new RegExp("^[+-]?[0-9]*([.,][0-9]{0," + control.decimals + "})?$")
    }

    onValueChanged: {
        if (!activeFocus) text = Number(value).toFixed(decimals);
    }

    onEditingFinished: {
        const parsed = text.trim() === "" ? NaN : Number(text.replace(",", "."));
        if (Number.isFinite(parsed)) {
            const nextValue = Math.max(minimum, Math.min(maximum, parsed));
            valueEdited(nextValue);
            text = nextValue.toFixed(decimals);
        } else {
            text = Number(value).toFixed(decimals);
        }
    }

    background: Rectangle {
        color: control.enabled ? (control.hovered ? theme.surfaceHover : theme.controlBackground) : theme.panelHeader
        border.color: control.activeFocus ? theme.focusColor : theme.controlBorder
        border.width: control.activeFocus ? 1.5 : 1
        radius: theme.smallRadius
    
        Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
        Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
    }

    selectionColor: theme.selectedSurface
    selectedTextColor: theme.textPrimary
    placeholderTextColor: theme.textMuted
}
