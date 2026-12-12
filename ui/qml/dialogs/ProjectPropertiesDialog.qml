// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ".." as Ui
import "../controls" as Controls

Dialog {
    id: root
    objectName: "projectPropertiesDialog"
    readonly property QtObject theme: Ui.Theme
    title: ""
    modal: true
    anchors.centerIn: parent
    width: Math.min(520, parent ? Math.max(320, parent.width - 24) : 520)
    height: Math.min(500, parent ? Math.max(360, parent.height - 24) : 500)
    padding: 0

    background: Rectangle {
        color: theme.panelHeader
        border.color: theme.controlBorder
        border.width: 1
        radius: 4
    
        Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
        Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
    }

    contentItem: ColumnLayout {
        anchors.fill: parent
        spacing: 0

        Rectangle {
            Layout.fillWidth: true
                        Layout.minimumWidth: 0
            Layout.preferredHeight: 46
            color: theme.panelHeader
            border.color: theme.controlBorder
            border.width: 1

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 16
                anchors.rightMargin: 16

                Text { font.family: theme.fontFamily;
                    text: "Propriedades do projeto"
                    font.pixelSize: 12
                    font.bold: true
                    color: theme.textPrimary
                
                    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                }

                Item { Layout.fillWidth: true
                        Layout.minimumWidth: 0 }

                Text { font.family: theme.fontFamily;
                    text: "Padrões do projeto"
                    font.pixelSize: 11
                    font.bold: true
                    color: theme.textMuted
                
                    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                }
            }
        
            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
            Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
        }

        ScrollView {
            id: mainScroll
            Layout.fillWidth: true
                        Layout.minimumWidth: 0
            Layout.fillHeight: true
            clip: true
            contentWidth: availableWidth
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            ScrollBar.vertical.policy: ScrollBar.AsNeeded

            ColumnLayout {
                x: 16
                width: Math.max(0, mainScroll.availableWidth - 32)
                spacing: 12

                Item { implicitHeight: 8 }

                Text { font.family: theme.fontFamily;
                    text: "Presets de projeto"
                    font.pixelSize: 11
                    font.bold: true
                    color: theme.textMuted
                
                    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                }

                GridLayout {
                    columns: width > 360 ? 2 : 1
                    Layout.fillWidth: true
                        Layout.minimumWidth: 0
                    rowSpacing: 8
                    columnSpacing: 8

                    Controls.DesignButton {
                        objectName: "preset1080p60"
                        text: "1080p 60 fps (Full HD)"
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        implicitHeight: 36
                        onClicked: { widthInput.text = "1920"; heightInput.text = "1080"; fpsInput.text = "60"; bitrateInput.text = "16"; }
                        
                        
                    }

                    Controls.DesignButton {
                        objectName: "preset1080p30"
                        text: "1080p 30 fps (Full HD)"
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        implicitHeight: 36
                        onClicked: { widthInput.text = "1920"; heightInput.text = "1080"; fpsInput.text = "30"; bitrateInput.text = "12"; }
                        
                        
                    }

                    Controls.DesignButton {
                        objectName: "preset4k60"
                        text: "4K UHD 60 fps (3840x2160)"
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        implicitHeight: 36
                        onClicked: { widthInput.text = "3840"; heightInput.text = "2160"; fpsInput.text = "60"; bitrateInput.text = "40"; }
                        
                        
                    }

                    Controls.DesignButton {
                        objectName: "presetVertical"
                        text: "Vertical 1080x1920 (Reels/Shorts)"
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        implicitHeight: 36
                        onClicked: { widthInput.text = "1080"; heightInput.text = "1920"; fpsInput.text = "60"; bitrateInput.text = "16"; }
                        
                        
                    }
                }

                Rectangle { Layout.fillWidth: true
                        Layout.minimumWidth: 0; height: 1; color: theme.border 
                    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                }

                GridLayout {
                    columns: width >= 420 ? 2 : 1
                    Layout.fillWidth: true
                        Layout.minimumWidth: 0
                    rowSpacing: 10
                    columnSpacing: 14

                    Text { font.family: theme.fontFamily;
                        text: "Largura do Quadro (px):"
                        color: theme.textMuted
                        font.pixelSize: 11
                        Layout.preferredWidth: 172
                    
                        Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                    }
                    TextField {
                        id: widthInput
                        objectName: "projectWidthInput"
                        text: projectVm.projectWidth.toString()
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        implicitHeight: 36
                        color: theme.textPrimary
                        font.family: theme.fontFamily
                        background: Rectangle { color: theme.controlBackground; border.color: widthInput.activeFocus ? theme.textMuted : theme.border; radius: 3 
                            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                            Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                        }
                    
                        selectionColor: theme.selectedSurface
                        selectedTextColor: theme.textPrimary
                        placeholderTextColor: theme.textMuted
                    }

                    Text { font.family: theme.fontFamily;
                        text: "Altura do Quadro (px):"
                        color: theme.textMuted
                        font.pixelSize: 11
                        Layout.preferredWidth: 172
                    
                        Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                    }
                    TextField {
                        id: heightInput
                        objectName: "projectHeightInput"
                        text: projectVm.projectHeight.toString()
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        implicitHeight: 36
                        color: theme.textPrimary
                        font.family: theme.fontFamily
                        background: Rectangle { color: theme.controlBackground; border.color: heightInput.activeFocus ? theme.textMuted : theme.border; radius: 3 
                            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                            Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                        }
                    
                        selectionColor: theme.selectedSurface
                        selectedTextColor: theme.textPrimary
                        placeholderTextColor: theme.textMuted
                    }

                    Text { font.family: theme.fontFamily;
                        text: "Taxa de Quadros (FPS):"
                        color: theme.textMuted
                        font.pixelSize: 11
                        Layout.preferredWidth: 172
                    
                        Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                    }
                    TextField {
                        id: fpsInput
                        objectName: "projectFpsInput"
                        text: projectVm.projectFps.toString()
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        implicitHeight: 36
                        color: theme.textPrimary
                        font.family: theme.fontFamily
                        background: Rectangle { color: theme.controlBackground; border.color: fpsInput.activeFocus ? theme.textMuted : theme.border; radius: 3 
                            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                            Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                        }
                    
                        selectionColor: theme.selectedSurface
                        selectedTextColor: theme.textPrimary
                        placeholderTextColor: theme.textMuted
                    }

                    Text { font.family: theme.fontFamily;
                        text: "Taxa de Bits Padrão (Mbps):"
                        color: theme.textMuted
                        font.pixelSize: 11
                        Layout.preferredWidth: 172
                    
                        Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                    }
                    TextField {
                        id: bitrateInput
                        objectName: "projectBitrateInput"
                        text: projectVm.projectBitrateMbps.toString()
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        implicitHeight: 36
                        color: theme.textPrimary
                        font.family: theme.fontFamily
                        background: Rectangle { color: theme.controlBackground; border.color: bitrateInput.activeFocus ? theme.textMuted : theme.border; radius: 3 
                            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                            Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                        }
                    
                        selectionColor: theme.selectedSurface
                        selectedTextColor: theme.textPrimary
                        placeholderTextColor: theme.textMuted
                    }

                    Text { font.family: theme.fontFamily;
                        text: "Cache na Memória (MB):"
                        color: theme.textMuted
                        font.pixelSize: 11
                        Layout.preferredWidth: 172
                    
                        Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                    }
                    TextField {
                        id: ramLimitInput
                        text: projectVm.ramCacheLimitMb.toString()
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        implicitHeight: 36
                        color: theme.textPrimary
                        font.family: theme.fontFamily
                        background: Rectangle { color: theme.controlBackground; border.color: ramLimitInput.activeFocus ? theme.textMuted : theme.border; radius: 3 
                            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                            Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                        }
                    
                        selectionColor: theme.selectedSurface
                        selectedTextColor: theme.textPrimary
                        placeholderTextColor: theme.textMuted
                    }
                }

                Rectangle { Layout.fillWidth: true
                        Layout.minimumWidth: 0; height: 1; color: theme.border 
                    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                }

                RowLayout {
                    Layout.fillWidth: true
                        Layout.minimumWidth: 0
                    spacing: 8
                    CheckBox {
                        id: saveAsDefaultCheck
                        objectName: "saveProjectSettingsAsDefault"
                        checked: false
                    }
                    Text { font.family: theme.fontFamily;
                        text: "Iniciar novos projetos com estas definições salvas"
                        color: theme.textPrimary
                        font.pixelSize: 11
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        wrapMode: Text.WordWrap
                    
                        Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                    }
                }

                Item { implicitHeight: 8 }
            }
        }

        Rectangle {
            Layout.fillWidth: true
                        Layout.minimumWidth: 0
            Layout.preferredHeight: 52
            color: theme.controlBackground
            border.color: theme.controlBorder
            border.width: 1

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 16
                anchors.rightMargin: 16
                spacing: 8

                Item { Layout.fillWidth: true
                        Layout.minimumWidth: 0 }

                Controls.DesignButton {
                    objectName: "cancelProjectPropertiesButton"
                    text: "Cancelar"
                    implicitWidth: 90
                    implicitHeight: 36
                    onClicked: root.close()
                    
                    
                }

                Controls.DesignButton {
                    objectName: "applyProjectPropertiesButton"
                    text: "Aplicar e Salvar"
                    implicitWidth: 120
                    implicitHeight: 36
                    onClicked: {
                         
                        let w = Math.min(7680, Math.max(320, parseInt(widthInput.text) || 1920)) & ~1;
                        let h = Math.min(7680, Math.max(240, parseInt(heightInput.text) || 1080)) & ~1;
                        let fps = Math.min(120, Math.max(1, parseFloat(fpsInput.text.replace(",", ".")) || 60.0));
                        let br = Math.min(500, Math.max(1, parseInt(bitrateInput.text) || 50));
                        let ramMb = Math.min(16384, Math.max(64, parseInt(ramLimitInput.text) || 512));

                        projectVm.applyProjectSettings(w, h, fps, br, saveAsDefaultCheck.checked);
                        projectVm.ramCacheLimitMb = ramMb;
                        root.close();
                    }
                    
                    
                }
            }
        
            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
            Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
        }
    }

    onOpened: {
        widthInput.text = projectVm.projectWidth.toString();
        heightInput.text = projectVm.projectHeight.toString();
        fpsInput.text = projectVm.projectFps.toString();
        bitrateInput.text = projectVm.projectBitrateMbps.toString();
        ramLimitInput.text = projectVm.ramCacheLimitMb.toString();
    }

    enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: theme.popupDuration; easing.type: Easing.OutCubic } }
    exit: Transition { NumberAnimation { property: "opacity"; from: 1; to: 0; duration: theme.popupDuration; easing.type: Easing.InCubic } }
}
