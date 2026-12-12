// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls
import ".." as Ui

ComboBox {
    id: control
    readonly property QtObject theme: Ui.Theme

    property var optionEnabledProvider: null
    property var optionTextProvider: null

    implicitHeight: theme.controlHeight
    font.family: theme.fontFamily
    font.pixelSize: theme.bodySize
    hoverEnabled: true

    contentItem: Item {
        implicitWidth: label.implicitWidth + 38
        implicitHeight: label.implicitHeight

        Text {
            id: label
            anchors.fill: parent
            anchors.leftMargin: 10
            anchors.rightMargin: 30
            text: control.optionTextProvider && control.currentIndex >= 0
                  ? control.optionTextProvider(control.currentIndex) : control.displayText
            color: control.enabled ? theme.textPrimary : theme.textMuted
            font: control.font
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
        
            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
        }
    }

    indicator: DesignIcon {
        name: "down"
        color: theme.textSecondary
        width: 16; height: 16
        x: control.width - width - 12
        y: (control.height - height) / 2
    
        Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
    }

    delegate: ItemDelegate {
        id: optionDelegate
        required property int index
        width: control.width - 8
        height: 40
        highlighted: control.highlightedIndex === index
        hoverEnabled: true
        enabled: control.optionEnabledProvider
                 ? control.optionEnabledProvider(index) : true

        contentItem: Text {
            anchors.fill: parent
            anchors.leftMargin: 10
            anchors.rightMargin: 8
            text: control.optionTextProvider
                  ? control.optionTextProvider(optionDelegate.index)
                  : control.textAt(optionDelegate.index)
            color: optionDelegate.enabled ? theme.textPrimary : theme.textMuted
            font: control.font
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
        
            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
        }

        background: Rectangle {
            color: optionDelegate.highlighted || optionDelegate.hovered
                   ? theme.surfaceHover : "transparent"
            radius: 4
        
            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
        }
    }

    popup: Popup {
        y: control.height - 1
        width: control.width
        height: Math.min(options.implicitHeight + 8, 240)
        padding: 4
        clip: true

        contentItem: ListView {
            id: options
            clip: true
            implicitHeight: contentHeight
            model: control.delegateModel
            currentIndex: control.highlightedIndex
            ScrollIndicator.vertical: ScrollIndicator { }
        }

        background: Rectangle {
            color: theme.panelHeader
            border.color: theme.borderStrong
            radius: theme.smallRadius
        
            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
            Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
        }
    
        enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: theme.popupDuration; easing.type: Easing.OutCubic } }
        exit: Transition { NumberAnimation { property: "opacity"; from: 1; to: 0; duration: theme.popupDuration; easing.type: Easing.InCubic } }
    }

    background: Rectangle {
        color: control.enabled
               ? (control.hovered ? theme.surfaceHover : theme.controlBackground)
               : theme.panelHeader
        border.color: control.visualFocus ? theme.focusColor : theme.controlBorder
        border.width: 1
        radius: theme.smallRadius
    
        Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
        Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
    }
}

