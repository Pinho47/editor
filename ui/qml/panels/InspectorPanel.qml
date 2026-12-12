// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ".." as Ui
import "../controls" as Controls

Rectangle {
    id: root
    readonly property QtObject theme: Ui.Theme
    color: theme.panelBackground
    radius: theme.panelRadius
    border.color: theme.border
    border.width: 1

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: theme.panelPadding
        spacing: 8

        RowLayout {
            Layout.fillWidth: true
                            Layout.minimumWidth: 0
            spacing: 8

            Text { font.family: theme.fontFamily;
                text: "Propriedades"
                font.pixelSize: theme.titleSize
                font.bold: true
                font.letterSpacing: 0
                color: theme.textPrimary
            
                Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
            }

            Item { Layout.fillWidth: true
                            Layout.minimumWidth: 0 }

            Rectangle {
                visible: projectVm.selectedClipId !== ""
                implicitHeight: 18
                implicitWidth: clipTypeBadgeText.implicitWidth + 10
                radius: 3
                color: theme.controlBackground
                border.color: theme.border
                border.width: 1

                Text { font.family: theme.fontFamily;
                    id: clipTypeBadgeText
                    anchors.centerIn: parent
                    text: projectVm.isSelectedClipText ? "TEXTO" : (projectVm.selectedClipProps.hasVideo === false ? "ÁUDIO" : "VÍDEO")
                    font.pixelSize: 11
                    font.bold: true
                    color: theme.textSecondary
                
                    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                }
            
                Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
            }
        }

        Rectangle {
            Layout.fillWidth: true
                            Layout.minimumWidth: 0
            height: 1
            color: theme.controlBackground
        
            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
        }

        ScrollView {
            id: inspectorScroll
            objectName: "inspectorClipProperties"
            Layout.fillWidth: true
                            Layout.minimumWidth: 0
            Layout.fillHeight: true
            clip: true
            visible: projectVm.selectedClipId !== ""
            contentWidth: availableWidth
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            ScrollBar.vertical.policy: ScrollBar.AsNeeded

            ColumnLayout {
                width: Math.max(0, inspectorScroll.availableWidth - 12)
                spacing: 22
                enabled: projectVm.selectedClipProps.locked !== true

                Text {
                    objectName: "inspectorLockedNotice"
                    visible: projectVm.selectedClipProps.locked === true
                    Layout.fillWidth: true
                    text: "Faixa bloqueada: desbloqueie a faixa para editar este clipe."
                    wrapMode: Text.Wrap
                    font.family: theme.fontFamily
                    font.pixelSize: theme.secondarySize
                    color: theme.warning
                }

                Rectangle {
                    Layout.fillWidth: true
                            Layout.minimumWidth: 0
                    implicitHeight: clipTitleCol.implicitHeight + 16
                    radius: 4
                    color: theme.panelBackground
                    border.color: theme.border
                    border.width: 1

                    ColumnLayout {
                        id: clipTitleCol
                        anchors.fill: parent
                        anchors.margins: 10
                        spacing: 2

                        Text { font.family: theme.fontFamily;
                            text: "Clipe selecionado"
                            font.pixelSize: 11
                            font.bold: true
                            color: theme.textMuted
                        
                            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                        }

                        Text { font.family: theme.fontFamily;
                            text: projectVm.selectedClipProps.name || "Clipe"
                            font.pixelSize: 11
                            font.bold: true
                            color: theme.textPrimary
                            elide: Text.ElideMiddle
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                        
                            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                        }

                        Text { font.family: theme.fontFamily;
                            visible: projectVm.selectedClipProps.linkId !== undefined
                                     && projectVm.selectedClipProps.linkId !== ""
                            text: "Áudio e vídeo vinculados"
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            font.pixelSize: 11
                            color: theme.textMuted
                        
                            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                        }
                    }
                
                    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                    Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                }

                ColumnLayout {
                    objectName: "clipOpacityControls"
                    Layout.fillWidth: true
                            Layout.minimumWidth: 0
                    spacing: 4
                    visible: projectVm.isSelectedClipText || projectVm.selectedClipProps.hasVideo === true
                    RowLayout {
                        Layout.fillWidth: true
                            Layout.minimumWidth: 0
                        Text { font.family: theme.fontFamily; text: "Opacidade"; color: theme.textSecondary; font.pixelSize: 11; Layout.fillWidth: true
                            Layout.minimumWidth: 0 
                            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                        }
                        Text { font.family: theme.fontFamily; text: projectVm.selectedClipProps.opacity !== undefined ? Math.round(projectVm.selectedClipProps.opacity * 100) + "%" : "100%"; color: theme.textPrimary; font.pixelSize: 11; font.bold: true 
                            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                        }
                    }
                    Controls.DesignSlider {
                        id: opacitySlider
                        Layout.fillWidth: true
                            Layout.minimumWidth: 0
                        from: 0.0
                        to: 1.0
                        value: projectVm.selectedClipProps.opacity !== undefined ? projectVm.selectedClipProps.opacity : 1.0
                        onMoved: projectVm.updateClipProperty(projectVm.selectedClipId, "opacity", value)

                        
                        
                    }
                }

                Controls.DesignSection {
                    objectName: "transformColumnSection"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    visible: projectVm.selectedClipProps.hasVideo === true
                    title: "Transformação"
                    expanded: true
                    ColumnLayout {
                        id: transformColumn
                        Layout.fillWidth: true
                        spacing: 8

                        

                        GridLayout {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            columns: width >= 230 ? 2 : 1
                            columnSpacing: 8
                            rowSpacing: 6

                            ColumnLayout {
                                Layout.fillWidth: true
                            Layout.minimumWidth: 0
                                spacing: 3
                                Text { font.family: theme.fontFamily; text: "Posição X"; color: theme.textSecondary; font.pixelSize: 11 
                                    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                                }
                                Controls.ThemeNumberField {
                                    Layout.fillWidth: true
                            Layout.minimumWidth: 0
                                    minimum: -10000
                                    maximum: 10000
                                    value: Number(projectVm.selectedClipProps.positionX || 0)
                                    onValueEdited: function(value) {
                                        projectVm.updateClipProperty(projectVm.selectedClipId, "positionX", value)
                                    }
                                }
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                            Layout.minimumWidth: 0
                                spacing: 3
                                Text { font.family: theme.fontFamily; text: "Posição Y"; color: theme.textSecondary; font.pixelSize: 11 
                                    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                                }
                                Controls.ThemeNumberField {
                                    Layout.fillWidth: true
                            Layout.minimumWidth: 0
                                    minimum: -10000
                                    maximum: 10000
                                    value: Number(projectVm.selectedClipProps.positionY || 0)
                                    onValueEdited: function(value) {
                                        projectVm.updateClipProperty(projectVm.selectedClipId, "positionY", value)
                                    }
                                }
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                            Layout.minimumWidth: 0
                                spacing: 3
                                Text { font.family: theme.fontFamily; text: "Escala (%)"; color: theme.textSecondary; font.pixelSize: 11 
                                    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                                }
                                Controls.ThemeNumberField {
                                    Layout.fillWidth: true
                            Layout.minimumWidth: 0
                                    minimum: 5
                                    maximum: 1000
                                    value: Math.round(Number(projectVm.selectedClipProps.scale || 1) * 100)
                                    onValueEdited: function(value) {
                                        projectVm.updateClipProperty(projectVm.selectedClipId, "scale", value / 100)
                                    }
                                }
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                            Layout.minimumWidth: 0
                                spacing: 3
                                Text { font.family: theme.fontFamily; text: "Rotação (°)"; color: theme.textSecondary; font.pixelSize: 11 
                                    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                                }
                                Controls.ThemeNumberField {
                                    Layout.fillWidth: true
                            Layout.minimumWidth: 0
                                    minimum: -360
                                    maximum: 360
                                    value: Number(projectVm.selectedClipProps.rotationDegrees || 0)
                                    onValueEdited: function(value) {
                                        projectVm.updateClipProperty(projectVm.selectedClipId, "rotationDegrees", value)
                                    }
                                }
                            }
                        }
                    }
                }

                Controls.DesignSection {
                    objectName: "cropColumnSection"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    visible: projectVm.selectedClipProps.hasVideo === true
                    title: "Recorte"
                    expanded: false
                    ColumnLayout {
                        id: cropColumn
                        Layout.fillWidth: true
                        spacing: 7

                        
                        

                        GridLayout {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            columns: width >= 230 ? 2 : 1
                            columnSpacing: 8
                            rowSpacing: 6

                            ColumnLayout {
                                Layout.fillWidth: true
                            Layout.minimumWidth: 0
                                spacing: 3
                                Text { font.family: theme.fontFamily; text: "Esquerda"; color: theme.textSecondary; font.pixelSize: 11 
                                    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                                }
                                Controls.ThemeNumberField {
                                    Layout.fillWidth: true
                            Layout.minimumWidth: 0
                                    minimum: 0
                                    maximum: 45
                                    decimals: 1
                                    value: Number(projectVm.selectedClipProps.cropLeft || 0) * 100
                                    onValueEdited: function(value) {
                                        projectVm.updateClipProperty(projectVm.selectedClipId, "cropLeft", value / 100)
                                    }
                                }
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                            Layout.minimumWidth: 0
                                spacing: 3
                                Text { font.family: theme.fontFamily; text: "Direita"; color: theme.textSecondary; font.pixelSize: 11 
                                    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                                }
                                Controls.ThemeNumberField {
                                    Layout.fillWidth: true
                            Layout.minimumWidth: 0
                                    minimum: 0
                                    maximum: 45
                                    decimals: 1
                                    value: Number(projectVm.selectedClipProps.cropRight || 0) * 100
                                    onValueEdited: function(value) {
                                        projectVm.updateClipProperty(projectVm.selectedClipId, "cropRight", value / 100)
                                    }
                                }
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                            Layout.minimumWidth: 0
                                spacing: 3
                                Text { font.family: theme.fontFamily; text: "Superior"; color: theme.textSecondary; font.pixelSize: 11 
                                    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                                }
                                Controls.ThemeNumberField {
                                    Layout.fillWidth: true
                            Layout.minimumWidth: 0
                                    minimum: 0
                                    maximum: 45
                                    decimals: 1
                                    value: Number(projectVm.selectedClipProps.cropTop || 0) * 100
                                    onValueEdited: function(value) {
                                        projectVm.updateClipProperty(projectVm.selectedClipId, "cropTop", value / 100)
                                    }
                                }
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                            Layout.minimumWidth: 0
                                spacing: 3
                                Text { font.family: theme.fontFamily; text: "Inferior"; color: theme.textSecondary; font.pixelSize: 11 
                                    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                                }
                                Controls.ThemeNumberField {
                                    Layout.fillWidth: true
                            Layout.minimumWidth: 0
                                    minimum: 0
                                    maximum: 45
                                    decimals: 1
                                    value: Number(projectVm.selectedClipProps.cropBottom || 0) * 100
                                    onValueEdited: function(value) {
                                        projectVm.updateClipProperty(projectVm.selectedClipId, "cropBottom", value / 100)
                                    }
                                }
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            spacing: 10

                            CheckBox {
                                id: flipHorizontalCheck
                                implicitWidth: 18
                                implicitHeight: 20
                                checked: projectVm.selectedClipProps.flipHorizontal === true
                                onToggled: projectVm.updateClipProperty(projectVm.selectedClipId, "flipHorizontal", checked ? 1 : 0)
                                indicator: Rectangle {
                                    x: 0
                                    y: flipHorizontalCheck.height / 2 - height / 2
                                    implicitWidth: 16
                                    implicitHeight: 16
                                    radius: 3
                                    color: flipHorizontalCheck.checked ? theme.selectedSurface : theme.controlBackground
                                    border.color: flipHorizontalCheck.checked ? theme.selectedBorder : theme.border
                                    Text { font.family: theme.fontFamily;
                                        anchors.centerIn: parent
                                        visible: flipHorizontalCheck.checked
                                        text: "✓"
                                        color: theme.textPrimary
                                        font.pixelSize: 11
                                        font.bold: true
                                    
                                        Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                                    }
                                
                                    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                                    Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                                }
                                contentItem: Item {}
                            }
                            Text { font.family: theme.fontFamily; text: "Horizontal"; color: theme.textSecondary; font.pixelSize: 11 
                                Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                            }

                            CheckBox {
                                id: flipVerticalCheck
                                implicitWidth: 18
                                implicitHeight: 20
                                checked: projectVm.selectedClipProps.flipVertical === true
                                onToggled: projectVm.updateClipProperty(projectVm.selectedClipId, "flipVertical", checked ? 1 : 0)
                                indicator: Rectangle {
                                    x: 0
                                    y: flipVerticalCheck.height / 2 - height / 2
                                    implicitWidth: 16
                                    implicitHeight: 16
                                    radius: 3
                                    color: flipVerticalCheck.checked ? theme.selectedSurface : theme.controlBackground
                                    border.color: flipVerticalCheck.checked ? theme.selectedBorder : theme.border
                                    Text { font.family: theme.fontFamily;
                                        anchors.centerIn: parent
                                        visible: flipVerticalCheck.checked
                                        text: "✓"
                                        color: theme.textPrimary
                                        font.pixelSize: 11
                                        font.bold: true
                                    
                                        Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                                    }
                                
                                    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                                    Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                                }
                                contentItem: Item {}
                            }
                            Text { font.family: theme.fontFamily; text: "Vertical"; color: theme.textSecondary; font.pixelSize: 11 
                                Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                            }
                            Item { Layout.fillWidth: true
                            Layout.minimumWidth: 0 }
                        }
                    }
                }

                Controls.DesignSection {
                    objectName: "motionSection"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    visible: projectVm.selectedClipProps.hasVideo === true
                    title: "Zoom animado"
                    expanded: false
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        Text {
                            text: "Varia o zoom ao longo do clipe, sobre a escala da transformação."
                            color: theme.textMuted
                            font.pixelSize: 11
                            wrapMode: Text.WordWrap
                            Layout.fillWidth: true
                        
                            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                        }
                        Repeater {
                            model: [{label: "Zoom inicial (%)", key: "zoomStart"},
                                    {label: "Zoom final (%)", key: "zoomEnd"}]
                            ColumnLayout {
                                required property var modelData
                                Layout.fillWidth: true
                                Text { text: modelData.label; color: theme.textSecondary; font.pixelSize: 11 
                                    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                                }
                                Controls.ThemeNumberField {
                                    objectName: modelData.key + "Field"
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 0
                                    minimum: 5; maximum: 1000
                                    value: Number(projectVm.selectedClipProps[modelData.key] || 1) * 100
                                    onValueEdited: function(value) {
                                        projectVm.updateClipProperty(projectVm.selectedClipId, modelData.key, value / 100)
                                    }
                                }
                            }
                        }
                        Controls.ThemeComboBox {
                            objectName: "zoomEasingSelector"
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            model: ["Movimento linear", "Início e fim suaves"]
                            currentIndex: projectVm.selectedClipProps.zoomEasing === undefined ? 1 : projectVm.selectedClipProps.zoomEasing
                            onActivated: projectVm.updateClipProperty(projectVm.selectedClipId, "zoomEasing", currentIndex)
                        }
                    }
                }

                Controls.DesignSection {
                    objectName: "effectsSection"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    visible: projectVm.selectedClipProps.hasVideo === true
                    title: "Efeitos"
                    expanded: false
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        Controls.ThemeComboBox {
                            objectName: "effectPresetSelector"
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            model: ["Original", "Preto e branco", "Sépia", "Negativo"]
                            currentIndex: Number(projectVm.selectedClipProps.effectPreset || 0)
                            onActivated: projectVm.updateClipProperty(projectVm.selectedClipId, "effectPreset", currentIndex)
                        }
                        Text {
                            text: "Vinheta: " + Math.round(Number(projectVm.selectedClipProps.vignette || 0) * 100) + "%"
                            color: theme.textSecondary
                            font.pixelSize: 11
                        
                            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                        }
                        Controls.DesignSlider {
                            objectName: "vignetteSlider"
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            from: 0; to: 1
                            value: Number(projectVm.selectedClipProps.vignette || 0)
                            onMoved: projectVm.updateClipProperty(projectVm.selectedClipId, "vignette", value)
                        }
                    }
                }

                Controls.DesignSection {
                    objectName: "colorColumnSection"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    visible: projectVm.selectedClipProps.hasVideo === true
                    title: "Cor"
                    expanded: false
                    ColumnLayout {
                        id: colorColumn
                        Layout.fillWidth: true
                        spacing: 7

                        
                        Text { font.family: theme.fontFamily;
                            text: "Exposição, contraste, saturação e temperatura por clipe."
                            color: theme.textMuted
                            font.pixelSize: 11
                            wrapMode: Text.WordWrap
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                        
                            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                        }

                        GridLayout {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            columns: width >= 230 ? 2 : 1
                            columnSpacing: 8
                            rowSpacing: 6

                            ColumnLayout {
                                Layout.fillWidth: true
                            Layout.minimumWidth: 0
                                spacing: 3
                                Text { font.family: theme.fontFamily; text: "Exposição (EV)"; color: theme.textSecondary; font.pixelSize: 11 
                                    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                                }
                                Controls.ThemeNumberField {
                                    Layout.fillWidth: true
                            Layout.minimumWidth: 0
                                    minimum: -2
                                    maximum: 2
                                    decimals: 1
                                    value: Number(projectVm.selectedClipProps.colorExposure || 0)
                                    onValueEdited: function(value) {
                                        projectVm.updateClipProperty(projectVm.selectedClipId, "colorExposure", value)
                                    }
                                }
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                            Layout.minimumWidth: 0
                                spacing: 3
                                Text { font.family: theme.fontFamily; text: "Contraste (%)"; color: theme.textSecondary; font.pixelSize: 11 
                                    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                                }
                                Controls.ThemeNumberField {
                                    Layout.fillWidth: true
                            Layout.minimumWidth: 0
                                    minimum: -100
                                    maximum: 100
                                    value: Number(projectVm.selectedClipProps.colorContrast || 0) * 100
                                    onValueEdited: function(value) {
                                        projectVm.updateClipProperty(projectVm.selectedClipId, "colorContrast", value / 100)
                                    }
                                }
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                            Layout.minimumWidth: 0
                                spacing: 3
                                Text { font.family: theme.fontFamily; text: "Saturação (%)"; color: theme.textSecondary; font.pixelSize: 11 
                                    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                                }
                                Controls.ThemeNumberField {
                                    Layout.fillWidth: true
                            Layout.minimumWidth: 0
                                    minimum: -100
                                    maximum: 100
                                    value: Number(projectVm.selectedClipProps.colorSaturation || 0) * 100
                                    onValueEdited: function(value) {
                                        projectVm.updateClipProperty(projectVm.selectedClipId, "colorSaturation", value / 100)
                                    }
                                }
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                            Layout.minimumWidth: 0
                                spacing: 3
                                Text { font.family: theme.fontFamily; text: "Temperatura"; color: theme.textSecondary; font.pixelSize: 11 
                                    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                                }
                                Controls.ThemeNumberField {
                                    Layout.fillWidth: true
                            Layout.minimumWidth: 0
                                    minimum: -100
                                    maximum: 100
                                    value: Number(projectVm.selectedClipProps.colorTemperature || 0) * 100
                                    onValueEdited: function(value) {
                                        projectVm.updateClipProperty(projectVm.selectedClipId, "colorTemperature", value / 100)
                                    }
                                }
                            }
                        }
                    }
                }

                ColumnLayout {
                    objectName: "clipSpeedControls"
                    Layout.fillWidth: true
                            Layout.minimumWidth: 0
                    spacing: 4
                    visible: projectVm.selectedClipProps.hasVideo === true
                             && projectVm.selectedClipProps.hasAudio !== true
                             && !projectVm.isSelectedClipText
                    RowLayout {
                        Layout.fillWidth: true
                            Layout.minimumWidth: 0
                        Text { font.family: theme.fontFamily; text: "Velocidade"; color: theme.textSecondary; font.pixelSize: 11; Layout.fillWidth: true
                            Layout.minimumWidth: 0 
                            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                        }
                        Text { font.family: theme.fontFamily; text: (projectVm.selectedClipProps.speed || 1.0).toFixed(2) + "x"; color: theme.textPrimary; font.pixelSize: 11; font.bold: true 
                            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                        }
                    }
                    Controls.DesignSlider {
                        id: speedSlider
                        Layout.fillWidth: true
                            Layout.minimumWidth: 0
                        from: 0.25
                        to: 4.0
                        value: projectVm.selectedClipProps.speed || 1.0
                        onMoved: projectVm.updateClipProperty(projectVm.selectedClipId, "speed", value)

                        
                        
                    }
                }

                ColumnLayout {
                    objectName: "clipVolumeControls"
                    Layout.fillWidth: true
                            Layout.minimumWidth: 0
                    spacing: 4
                    visible: projectVm.selectedClipProps.hasAudio === true
                    RowLayout {
                        Layout.fillWidth: true
                            Layout.minimumWidth: 0
                        Text { font.family: theme.fontFamily; text: "Volume de Áudio"; color: theme.textSecondary; font.pixelSize: 11; Layout.fillWidth: true
                            Layout.minimumWidth: 0 
                            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                        }
                        Text { font.family: theme.fontFamily; text: Math.round((projectVm.selectedClipProps.volume !== undefined ? projectVm.selectedClipProps.volume : 1.0) * 100) + "%"; color: theme.textPrimary; font.pixelSize: 11; font.bold: true 
                            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                        }
                    }
                    Controls.DesignSlider {
                        id: volumeSlider
                        Layout.fillWidth: true
                            Layout.minimumWidth: 0
                        from: 0.0
                        to: 2.0
                        value: projectVm.selectedClipProps.volume !== undefined ? projectVm.selectedClipProps.volume : 1.0
                        onMoved: projectVm.updateClipProperty(projectVm.selectedClipId, "volume", value)

                        
                        
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                            Layout.minimumWidth: 0
                    height: 1
                    color: theme.border
                
                    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                            Layout.minimumWidth: 0
                    spacing: 5
                    visible: projectVm.selectedClipProps.hasVideo === true
                             && !projectVm.isSelectedClipText

                    RowLayout {
                        Layout.fillWidth: true
                            Layout.minimumWidth: 0
                        Text { font.family: theme.fontFamily;
                            text: "Fade com clipe anterior"
                            wrapMode: Text.WordWrap
                            color: theme.textSecondary
                            font.pixelSize: 11
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                        
                            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                        }
                        Text { font.family: theme.fontFamily;
                            text: Number(projectVm.selectedClipProps.crossDissolveSeconds || 0).toFixed(2) + "s"
                            color: theme.textPrimary
                            font.pixelSize: 11
                            font.bold: true
                        
                            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                        }
                        Button {
                            visible: projectVm.selectedClipProps.hasCrossDissolve === true
                            text: "Remover"
                            implicitHeight: 24
                            onClicked: projectVm.setCrossDissolve(projectVm.selectedClipId, 0)
                            background: Rectangle {
                                color: parent.hovered ? theme.border : theme.controlBackground
                                border.color: theme.border
                                radius: 4
                            
                                Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                                Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                            }
                            contentItem: Text { font.family: theme.fontFamily;
                                text: parent.text
                                color: theme.textPrimary
                                font.pixelSize: 11
                                horizontalAlignment: Text.AlignHCenter
                                verticalAlignment: Text.AlignVCenter
                            
                                Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                            }
                        }
                    }

                    Controls.DesignSlider {
                        id: crossDissolveSlider
                        Layout.fillWidth: true
                            Layout.minimumWidth: 0
                        from: 0.0
                        to: Math.max(1.0 / Math.max(1.0, projectVm.projectFps),
                                     Number(projectVm.selectedClipProps.crossDissolveMaxSeconds || 0))
                        stepSize: 1.0 / Math.max(1.0, projectVm.projectFps)
                        value: Number(projectVm.selectedClipProps.crossDissolveSeconds || 0)
                        enabled: projectVm.selectedClipProps.canCrossDissolve === true
                        onMoved: projectVm.setCrossDissolve(projectVm.selectedClipId, value)

                        
                        
                    }

                    Text { font.family: theme.fontFamily;
                        visible: projectVm.selectedClipProps.canCrossDissolve !== true
                                 && projectVm.selectedClipProps.hasCrossDissolve !== true
                        text: "Use clipes adjacentes desbloqueados na mesma faixa."
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        wrapMode: Text.WordWrap
                        color: theme.textMuted
                        font.pixelSize: 11
                    
                        Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                            Layout.minimumWidth: 0
                    height: 1
                    color: theme.border
                    visible: projectVm.selectedClipProps.hasVideo === true
                             && !projectVm.isSelectedClipText
                
                    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                }

                Text { font.family: theme.fontFamily;
                    text: "Fades"
                    font.pixelSize: 11
                    font.bold: true
                    font.letterSpacing: 0
                    color: theme.textMuted
                
                    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                            Layout.minimumWidth: 0
                    spacing: 4
                    RowLayout {
                        Layout.fillWidth: true
                            Layout.minimumWidth: 0
                        Text { font.family: theme.fontFamily; text: "Fade In (Entrada)"; color: theme.textSecondary; font.pixelSize: 11; Layout.fillWidth: true
                            Layout.minimumWidth: 0 
                            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                        }
                        Text { font.family: theme.fontFamily; text: projectVm.selectedClipFadeIn.toFixed(2) + "s"; color: theme.textPrimary; font.pixelSize: 11; font.bold: true 
                            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                        }
                    }
                    Controls.DesignSlider {
                        id: fadeInSlider
                        Layout.fillWidth: true
                            Layout.minimumWidth: 0
                        from: 0.0
                        to: Math.max(0.1, (projectVm.selectedClipProps.duration || 5.0))
                        stepSize: 0.05
                        value: projectVm.selectedClipFadeIn
                        onMoved: projectVm.selectedClipFadeIn = value

                        
                        
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                            Layout.minimumWidth: 0
                    spacing: 4
                    RowLayout {
                        Layout.fillWidth: true
                            Layout.minimumWidth: 0
                        Text { font.family: theme.fontFamily; text: "Fade Out (Saída)"; color: theme.textSecondary; font.pixelSize: 11; Layout.fillWidth: true
                            Layout.minimumWidth: 0 
                            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                        }
                        Text { font.family: theme.fontFamily; text: projectVm.selectedClipFadeOut.toFixed(2) + "s"; color: theme.textPrimary; font.pixelSize: 11; font.bold: true 
                            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                        }
                    }
                    Controls.DesignSlider {
                        id: fadeOutSlider
                        Layout.fillWidth: true
                            Layout.minimumWidth: 0
                        from: 0.0
                        to: Math.max(0.1, (projectVm.selectedClipProps.duration || 5.0))
                        stepSize: 0.05
                        value: projectVm.selectedClipFadeOut
                        onMoved: projectVm.selectedClipFadeOut = value

                        
                        
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                            Layout.minimumWidth: 0
                    spacing: 8
                    visible: projectVm.isSelectedClipText

                    Rectangle {
                        Layout.fillWidth: true
                            Layout.minimumWidth: 0
                        height: 1
                        color: theme.border
                    
                        Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                    }

                    Text { font.family: theme.fontFamily;
                        text: "Texto"
                        font.pixelSize: 11
                        font.bold: true
                        font.letterSpacing: 0
                        color: theme.textMuted
                    
                        Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                            Layout.minimumWidth: 0
                        spacing: 4

                        Text { font.family: theme.fontFamily; text: "Conteúdo do Texto"; color: theme.textSecondary; font.pixelSize: 11 
                            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                        }

                        ScrollView {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            implicitHeight: 74
                            clip: true

                            TextArea {
                                id: textEditorArea
                                property bool syncingText: false
                                property string editingClipId: ""
                                function commitText() {
                                    textCommitTimer.stop();
                                    if (editingClipId !== "") projectVm.updateClipText(editingClipId, text);
                                }
                                text: projectVm.selectedClipTextContent
                                color: theme.textPrimary
                                font.pixelSize: 11
                                wrapMode: TextEdit.Wrap
                                selectByMouse: true
                                background: Rectangle {
                                    color: theme.controlBackground
                                    border.color: textEditorArea.activeFocus ? theme.textMuted : theme.border
                                    border.width: 1
                                    radius: 3
                                
                                    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                                    Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                                }
                                onTextChanged: {
                                    if (syncingText) return;
                                    if (editingClipId === "") editingClipId = projectVm.selectedClipId;
                                    textCommitTimer.restart();
                                }
                                onActiveFocusChanged: {
                                    if (activeFocus) {
                                        editingClipId = projectVm.selectedClipId;
                                    } else {
                                        commitText();
                                        editingClipId = "";
                                    }
                                }
                            
                                selectionColor: theme.selectedSurface
                                selectedTextColor: theme.textPrimary
                                placeholderTextColor: theme.textMuted
                            }
                        }

                         
                        Timer {
                            id: textCommitTimer
                            interval: 250
                            repeat: false
                            onTriggered: textEditorArea.commitText()
                        }

                         
                        Connections {
                            target: projectVm
                            function onSelectionChanged() {
                                const switched = textEditorArea.editingClipId !== ""
                                    && textEditorArea.editingClipId !== projectVm.selectedClipId;
                                if (switched) textEditorArea.commitText();
                                if (!textEditorArea.activeFocus || switched) {
                                    textEditorArea.syncingText = true;
                                    textEditorArea.text = projectVm.selectedClipTextContent;
                                    textEditorArea.syncingText = false;
                                    textEditorArea.editingClipId = textEditorArea.activeFocus ? projectVm.selectedClipId : "";
                                }
                            }
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                            Layout.minimumWidth: 0
                        spacing: 4
                        RowLayout {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            Text { font.family: theme.fontFamily; text: "Tamanho da Fonte"; color: theme.textSecondary; font.pixelSize: 11; Layout.fillWidth: true
                            Layout.minimumWidth: 0 
                                Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                            }
                            Text { font.family: theme.fontFamily; text: projectVm.selectedClipTextFontSize + " px"; color: theme.textPrimary; font.pixelSize: 11; font.bold: true 
                                Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                            }
                        }
                        Controls.DesignSlider {
                            id: fontSizeSlider
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            from: 12
                            to: 200
                            stepSize: 1
                            value: projectVm.selectedClipTextFontSize
                            onMoved: projectVm.selectedClipTextFontSize = Math.round(value)

                            
                            
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                            Layout.minimumWidth: 0
                        spacing: 4

                        Text { font.family: theme.fontFamily; text: "Fonte"; color: theme.textSecondary; font.pixelSize: 11 
                            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                        }
                        Controls.ThemeComboBox {
                            id: textFontFamilySelector
                            objectName: "textFontFamilySelector"
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            model: projectVm.availableFontFamilies
                            currentIndex: Math.max(0, projectVm.availableFontFamilies.indexOf(projectVm.selectedClipTextFontFamily))
                            onActivated: projectVm.selectedClipTextFontFamily = currentValue
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                            Layout.minimumWidth: 0
                        spacing: 4

                        Text { font.family: theme.fontFamily; text: "Cor do Texto"; color: theme.textSecondary; font.pixelSize: 11 
                            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            spacing: 6
                            Repeater {
                                model: ["#FFFFFF", "#000000", "#FFEB3B", "#FF7043", "#F44336", "#4CAF50", "#29B6F6", "#AB47BC"]
                                Rectangle {
                                    objectName: "textColorSwatch_" + index
                                    Layout.preferredWidth: 18
                                    Layout.preferredHeight: 18
                                    radius: 3
                                    color: modelData
                                    border.width: projectVm.selectedClipProps.textColor === modelData ? 2 : 1
                                    border.color: projectVm.selectedClipProps.textColor === modelData ? theme.textPrimary : theme.borderStrong

                                    Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                                    MouseArea {
                                        anchors.fill: parent
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: projectVm.updateClipTextColor(projectVm.selectedClipId, modelData)
                                    }
                                }
                            }
                        }
                        TextField {
                            id: textHexField
                            objectName: "textColorHexField"
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            property bool syncingHex: false
                            text: projectVm.selectedClipProps.textColor || "#FFFFFF"
                            color: theme.textPrimary
                            font.pixelSize: 11
                            placeholderText: "#RRGGBB"
                            selectByMouse: true
                            maximumLength: 7
                            background: Rectangle {
                                color: theme.controlBackground
                                border.color: textHexField.activeFocus ? theme.textMuted : theme.border
                                border.width: 1
                                radius: 3

                                Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                                Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                            }
                            inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
                            property string editingClipId: ""
                            onEditingFinished: {
                                if (!syncingHex) projectVm.updateClipTextColor(editingClipId !== "" ? editingClipId : projectVm.selectedClipId, text);
                            }
                            onActiveFocusChanged: {
                                if (activeFocus) {
                                    editingClipId = projectVm.selectedClipId;
                                } else {
                                    syncingHex = true;
                                    text = projectVm.selectedClipProps.textColor || "#FFFFFF";
                                    syncingHex = false;
                                }
                            }
                            Connections {
                                target: projectVm
                                function onSelectionChanged() {
                                    if (textHexField.activeFocus && textHexField.editingClipId !== ""
                                            && textHexField.editingClipId !== projectVm.selectedClipId) {
                                        projectVm.updateClipTextColor(textHexField.editingClipId, textHexField.text);
                                        textHexField.editingClipId = projectVm.selectedClipId;
                                    } else if (textHexField.activeFocus) {
                                        return;
                                    }
                                    {
                                        textHexField.syncingHex = true;
                                        textHexField.text = projectVm.selectedClipProps.textColor || "#FFFFFF";
                                        textHexField.syncingHex = false;
                                    }
                                }
                            }
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                            Layout.minimumWidth: 0
                        spacing: 4

                        Text { font.family: theme.fontFamily; text: "Animações"; color: theme.textSecondary; font.pixelSize: 11 
                            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            spacing: 6
                            ColumnLayout {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                spacing: 2
                                Text { font.family: theme.fontFamily; text: "Entrada"; color: theme.textPrimary; font.pixelSize: 10 
                                    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                                }
                                Controls.ThemeComboBox {
                                    objectName: "textInAnimationSelector"
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 0
                                    model: ["Nenhuma", "Fade", "De baixo", "De cima", "Da esquerda", "Da direita", "Zoom"]
                                    currentIndex: Math.max(0, Math.min(6, projectVm.selectedClipProps.textInAnimation ?? 0))
                                    onActivated: projectVm.setSelectedClipTextInAnimation(currentIndex)
                                }
                            }
                            ColumnLayout {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                spacing: 2
                                Text { font.family: theme.fontFamily; text: "Saída"; color: theme.textPrimary; font.pixelSize: 10 
                                    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                                }
                                Controls.ThemeComboBox {
                                    objectName: "textOutAnimationSelector"
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 0
                                    model: ["Nenhuma", "Fade", "Para baixo", "Para cima", "Para a esquerda", "Para a direita", "Zoom"]
                                    currentIndex: Math.max(0, Math.min(6, projectVm.selectedClipProps.textOutAnimation ?? 0))
                                    onActivated: projectVm.setSelectedClipTextOutAnimation(currentIndex)
                                }
                            }
                        }

                        Rectangle {
                            id: textAnimationPreview
                            objectName: "textAnimationPreview"
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            implicitHeight: 72
                            radius: 4
                            color: theme.previewBackground
                            border.color: theme.border
                            border.width: 1
                            clip: true

                            readonly property real previewDuration: 2.0
                            property real animT: 0

                            function textAnimState(t, inAnim, outAnim, durSec, w, h) {
                                const K = 0.6;
                                const eased = function(p) { p = Math.max(0, Math.min(1, p)); return p * p * (3 - 2 * p); };
                                const applyAnim = function(type, e, entering, st) {
                                    switch (type) {
                                        case 1: st.alpha = entering ? e : 1 - e; break;
                                        case 2: st.dy = entering ? (1 - e) * h * 0.12 : e * h * 0.12; break;
                                        case 3: st.dy = -(entering ? (1 - e) : e) * h * 0.12; break;
                                        case 4: st.dx = -(entering ? (1 - e) : e) * w * 0.15; break;
                                        case 5: st.dx = (entering ? (1 - e) : e) * w * 0.15; break;
                                        case 6: {
                                            st.scale = entering ? 0.55 + 0.45 * e : 1 + 0.45 * e;
                                            st.alpha = entering ? e : 1 - e;
                                            break;
                                        }
                                        default: break;
                                    }
                                };
                                const st = { alpha: 1, dx: 0, dy: 0, scale: 1 };
                                const dur = Math.max(0.001, durSec);
                                if (inAnim > 0 && t >= 0 && t < K) {
                                    applyAnim(inAnim, eased(t / K), true, st);
                                } else if (outAnim > 0 && dur > K && t > dur - K) {
                                    applyAnim(outAnim, eased((t - (dur - K)) / K), false, st);
                                }
                                return st;
                            }

                            readonly property var animState:
                                textAnimState(animT, projectVm.selectedClipTextInAnimation,
                                              projectVm.selectedClipTextOutAnimation, previewDuration,
                                              width, height)

                            Timer {
                                interval: 16
                                repeat: true
                                running: projectVm.isSelectedClipText && projectVm.selectedClipId !== "" && textAnimationPreview.visible
                                onTriggered: textAnimationPreview.animT =
                                    (textAnimationPreview.animT + 0.016) % textAnimationPreview.previewDuration
                            }

                            Text {
                                id: animatedPreviewTitle
                                anchors.centerIn: parent
                                property string sourceText: projectVm.selectedClipTextContent
                                text: sourceText === ""
                                      ? "Texto de exemplo"
                                      : (sourceText.length > 22 ? sourceText.slice(0, 22) + "…" : sourceText)
                                font.family: projectVm.selectedClipTextFontFamily
                                font.pixelSize: 15
                                font.bold: true
                                color: projectVm.selectedClipProps.textColor || "#FFFFFF"
                                opacity: textAnimationPreview.animState.alpha
                                transform: [
                                    Translate { x: textAnimationPreview.animState.dx; y: textAnimationPreview.animState.dy },
                                    Scale { origin.x: animatedPreviewTitle.width / 2; origin.y: animatedPreviewTitle.height / 2
                                            xScale: textAnimationPreview.animState.scale; yScale: textAnimationPreview.animState.scale }
                                ]
                            }
                        }
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                            Layout.minimumWidth: 0
                    height: 1
                    color: theme.controlBackground
                
                    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                }





                Item { implicitHeight: 12 }
            }
        }

        Item {
            objectName: "inspectorEmptyState"
            Layout.fillWidth: true
                            Layout.minimumWidth: 0
            Layout.fillHeight: true
            visible: projectVm.selectedClipId === ""

            ColumnLayout {
                width: parent.width
                anchors.centerIn: parent
                spacing: 8

                Rectangle {
                    Layout.alignment: Qt.AlignHCenter
                    width: 44
                    height: 44
                    color: theme.panelHeader
                    border.color: theme.border
                    border.width: 1
                    radius: 8

                    Canvas {
                            property color paletteForeground: theme.textPrimary
                            onPaletteForegroundChanged: requestPaint()
                        anchors.centerIn: parent
                        width: 18
                        height: 18
                        onPaint: {
                            var ctx = getContext("2d");
                            ctx.reset();
                            ctx.strokeStyle = theme.borderStrong;
                            ctx.lineWidth = 1.5;

                            ctx.strokeRect(2, 4, 14, 10);
                            ctx.beginPath();
                            ctx.moveTo(9, 1);
                            ctx.lineTo(9, 4);
                            ctx.moveTo(9, 14);
                            ctx.lineTo(9, 17);
                            ctx.stroke();
                        }
                    }
                
                    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                    Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                }

                Text { font.family: theme.fontFamily;
                    Layout.fillWidth: true
                            Layout.minimumWidth: 0
                    Layout.alignment: Qt.AlignHCenter
                    text: "Nenhum clipe selecionado\nSelecione um clipe na timeline"
                    color: theme.textMuted
                    font.pixelSize: 11
                    horizontalAlignment: Text.AlignHCenter
                    lineHeight: 1.3
                    wrapMode: Text.WordWrap
                
                    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                }
            }
        }
    }

    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
    Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
}
