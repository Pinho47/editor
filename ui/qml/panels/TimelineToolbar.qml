// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ".." as Ui
import "../controls" as Controls

RowLayout {
    id: root
    objectName: "timelineToolbar"

    required property var timelinePanel
    property real playerWidth: 0
    readonly property bool showLabels: playerWidth >= 1150
    readonly property bool showZoomControls: playerWidth >= 680

    spacing: 4

    RowLayout {
        spacing: 3

        Controls.DesignButton {
            id: timelineActionsButton
            objectName: "timelineActionsButton"
            iconName: "more"
            tooltip: "Mais ações da timeline"
            onClicked: timelineActionsMenu.popup(timelineActionsButton, 0, timelineActionsButton.height)

            Menu {
                id: timelineActionsMenu
                objectName: "timelineActionsMenu"
                width: 260
                background: Rectangle {
                    color: theme.panelBackground
                    border.color: theme.controlBorder
                    radius: 6
                
                    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                    Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                }
                delegate: Controls.DesignTrackMenuItem {
                    implicitHeight: 40
                    contentItem: Text {
                        text: parent.text
                        color: parent.enabled ? theme.textPrimary : theme.textMuted
                        font.family: theme.fontFamily
                        font.pixelSize: 11
                        verticalAlignment: Text.AlignVCenter
                        leftPadding: 12
                    
                        Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                    }
                    background: Rectangle {
                        color: parent.highlighted ? theme.surfaceHover : "transparent"
                    
                        Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                    }
                }
                Controls.DesignTrackMenuItem {
                    objectName: "timelineAddTitleAction"
                    text: "Adicionar título"
                    onTriggered: projectVm.addTextClip("SEU TÍTULO AQUI", 3.0)
                }
                Controls.DesignTrackMenuItem {
                    objectName: "timelineDuplicateAction"
                    text: "Duplicar clipe · Ctrl+D"
                    enabled: projectVm.selectedClipId !== ""
                    onTriggered: projectVm.duplicateSelectedClip()
                }
                Controls.DesignTrackMenuItem {
                    objectName: "timelineRippleDeleteAction"
                    text: "Excluir e fechar espaço"
                    enabled: projectVm.selectedClipId !== ""
                    onTriggered: projectVm.rippleDeleteSelectedClip()
                }
                MenuSeparator {}
                Controls.DesignTrackMenuItem {
                    objectName: "timelineAddVideoTrackAction"
                    text: "Adicionar faixa de vídeo"
                    onTriggered: projectVm.addVideoTrack()
                }
                Controls.DesignTrackMenuItem {
                    objectName: "timelineAddAudioTrackAction"
                    text: "Adicionar faixa de áudio"
                    onTriggered: projectVm.addAudioTrack()
                }
                MenuSeparator { visible: !root.showZoomControls }
                Controls.DesignTrackMenuItem {
                    objectName: "timelineFitAction"
                    visible: !root.showZoomControls
                    text: "Ajustar sequência à largura visível"
                    onTriggered: root.timelinePanel.fitTimelineToContent()
                }
                Controls.DesignTrackMenuItem {
                    objectName: "timelineZoomOutAction"
                    visible: !root.showZoomControls
                    text: "Diminuir zoom"
                    onTriggered: root.timelinePanel.applyZoomAtCursor(root.timelinePanel.pixelsPerSecond * 0.85)
                }
                Controls.DesignTrackMenuItem {
                    objectName: "timelineZoomInAction"
                    visible: !root.showZoomControls
                    text: "Aumentar zoom"
                    onTriggered: root.timelinePanel.applyZoomAtCursor(root.timelinePanel.pixelsPerSecond * 1.15)
                }
            
                popupType: Popup.Item
                enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: theme.popupDuration; easing.type: Easing.OutCubic } }
                exit: Transition { NumberAnimation { property: "opacity"; from: 1; to: 0; duration: theme.popupDuration; easing.type: Easing.InCubic } }
            }
        }
    }

    Item {
        visible: root.showZoomControls
        Layout.fillWidth: true
        Layout.minimumWidth: 0
    }

    RowLayout {
        visible: root.showZoomControls
        spacing: 3

        Controls.DesignButton {
            objectName: "timelineFitButton"
            iconName: "timelineFit"
            tooltip: "Ajustar sequência à largura visível"
            onClicked: root.timelinePanel.fitTimelineToContent()
        }
        Controls.DesignButton {
            objectName: "timelineZoomOutButton"
            iconName: "minus"
            tooltip: "Diminuir zoom"
            onClicked: root.timelinePanel.applyZoomAtCursor(root.timelinePanel.pixelsPerSecond * 0.85)
        }
        Controls.DesignSlider {
            objectName: "timelineZoomSlider"
            Layout.preferredWidth: root.playerWidth >= 1000 ? 96 : 72
            implicitHeight: 36
            from: 1.0
            to: 150.0
            value: root.timelinePanel.pixelsPerSecond
            onMoved: root.timelinePanel.applyZoomAtCursor(value)
        }
        Controls.DesignButton {
            objectName: "timelineZoomInButton"
            iconName: "plus"
            tooltip: "Aumentar zoom"
            onClicked: root.timelinePanel.applyZoomAtCursor(root.timelinePanel.pixelsPerSecond * 1.15)
        }
    }

    readonly property QtObject theme: Ui.Theme
}
