// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import Editor.Diagnostic 1.0
import ".." as Ui

Rectangle {
    id: root
    objectName: "diagnosticPanel"
    readonly property QtObject theme: Ui.Theme
    color: theme.panelBackground

    DiagnosticViewModel {
        id: vm
        objectName: "diagnosticViewModel"
    }

    FileDialog {
        id: fileDialog
        title: "Selecionar arquivo de mídia para inspeção técnica"
        nameFilters: [
            "Arquivos de Vídeo, Áudio e Imagem (*.mp4 *.mov *.mkv *.webm *.avi *.wav *.aac *.mp3 *.flac *.y4m *.png *.jpg *.jpeg *.bmp *.webp *.gif *.tif *.tiff)",
            "Todos os arquivos (*.*)"
        ]
        onAccepted: {
            vm.inspectFile(selectedFile)
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 20
        spacing: 12

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Text { font.family: theme.fontFamily;
                text: "GPU e codecs"
                font.pixelSize: 11
                font.bold: true
                color: theme.textPrimary
                Layout.fillWidth: true
            
                Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
            }

            Button {
                objectName: "refreshGpuButton"
                text: vm.isRefreshing ? "Verificando..." : "Atualizar"
                enabled: !vm.isRefreshing
                onClicked: vm.refreshGpuList()
                background: Rectangle {
                    color: parent.down ? theme.panelHeader : (parent.hovered ? theme.surfaceHover : theme.panelHeader)
                    border.color: parent.hovered ? theme.textMuted : theme.border
                    border.width: 1
                    radius: 3
                
                    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                    Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                }
                contentItem: Text { font.family: theme.fontFamily;
                    text: parent.text
                    color: theme.textPrimary
                    font.pixelSize: 11
                    font.bold: true
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                
                    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 180
            color: theme.panelHeader
            border.color: theme.border
            border.width: 1
            radius: 4

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 14
                spacing: 8

                Text { font.family: theme.fontFamily;
                    text: "Adaptadores detectados"
                    font.pixelSize: 11
                    font.bold: true
                    color: theme.textMuted
                
                    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                }

                ListView {
                    id: gpuList
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    model: vm.adapters
                    spacing: 6

                    delegate: Rectangle {
                        width: gpuList.width
                        height: 48
                        color: modelData.isSoftware ? theme.controlBackground : theme.surfaceHover
                        border.color: modelData.isSoftware ? theme.surfaceHover : theme.border
                        border.width: 1
                        radius: 3

                        RowLayout {
                            anchors.fill: parent
                            anchors.margins: 10
                            spacing: 12

                            Rectangle {
                                width: 8
                                height: 8
                                radius: 4
                                color: modelData.isSoftware ? theme.textMuted : theme.textPrimary
                            
                                Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                            }

                            ColumnLayout {
                                spacing: 2
                                Layout.fillWidth: true

                                Text { font.family: theme.fontFamily;
                                    text: modelData.name + (modelData.isSoftware ? " [Software WARP]" : " [Hardware GPU]")
                                    font.pixelSize: 11
                                    font.bold: true
                                    color: theme.textPrimary
                                
                                    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                                }

                                Text { font.family: theme.fontFamily;
                                    text: "Fabricante: " + modelData.vendor + "  |  LUID: " + modelData.luid
                                    font.pixelSize: 11
                                    color: theme.textMuted
                                
                                    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                                }
                            }

                            Text {
                                text: "VRAM: " + modelData.vram
                                font.family: "Consolas"
                                font.pixelSize: 11
                                font.bold: true
                                color: theme.textPrimary
                            
                                Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                            }
                        }
                    
                        Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                        Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                    }
                }
            }
        
            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
            Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 170
            color: theme.panelHeader
            border.color: theme.border
            border.width: 1
            radius: 4

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 14
                spacing: 8

                Text { font.family: theme.fontFamily;
                    text: "Estado dos encoders (detalhes ao passar o cursor)"
                    font.pixelSize: 11
                    font.bold: true
                    color: theme.textMuted
                
                    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                }

                ListView {
                    id: encList
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    model: vm.encoderCapabilities
                    spacing: 4

                    delegate: Rectangle {
                        width: encList.width
                        height: 26
                        color: modelData.available ? theme.controlBackground : theme.panelBackground
                        border.color: modelData.available ? theme.border : theme.border
                        border.width: 1
                        radius: 3

                        HoverHandler { id: encoderHover }
                        ToolTip.visible: encoderHover.hovered
                                     && !modelData.available
                                     && modelData.unavailableReason !== ""
                        ToolTip.text: modelData.unavailableReason
                        ToolTip.delay: 350

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 10
                            spacing: 10

                            Rectangle {
                                width: 7
                                height: 7
                                radius: 3.5
                                color: modelData.available ? theme.textPrimary : theme.borderStrong
                            
                                Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                            }

                            Text { font.family: theme.fontFamily;
                                text: modelData.display
                                font.pixelSize: 11
                                font.bold: true
                                color: modelData.available ? theme.textPrimary : theme.textMuted
                                Layout.fillWidth: true
                                elide: Text.ElideRight
                            
                                Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                            }

                            Text { font.family: theme.fontFamily;
                                text: modelData.available ? "DISPONÍVEL" : "INDISP."
                                font.pixelSize: 11
                                font.bold: true
                                color: modelData.available ? theme.textSecondary : theme.textMuted
                            
                                Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                            }
                        }
                    
                        Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                        Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                    }
                }
            }
        
            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
            Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            color: theme.panelHeader
            border.color: theme.border
            border.width: 1
            radius: 4

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 14
                spacing: 8

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    Text { font.family: theme.fontFamily;
                        text: "Inspecionar mídia"
                        font.pixelSize: 11
                        font.bold: true
                        color: theme.textMuted
                        Layout.fillWidth: true
                    
                        Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                    }

                    Button {
                        text: "Inspecionar Arquivo de Vídeo / Áudio..."
                        onClicked: fileDialog.open()
                        background: Rectangle {
                            color: parent.down ? theme.panelHeader : (parent.hovered ? theme.border : theme.surfaceHover)
                            border.color: parent.hovered ? theme.textMuted : theme.borderStrong
                            border.width: 1
                            radius: 3
                        
                            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                            Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                        }
                        contentItem: Text { font.family: theme.fontFamily;
                            text: parent.text
                            color: theme.textPrimary
                            font.pixelSize: 11
                            font.bold: true
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                        
                            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                        }
                    }
                }

                Text { font.family: theme.fontFamily;
                    text: vm.mediaStatus
                    font.pixelSize: 11
                    color: vm.hasMediaInfo ? theme.textPrimary : theme.textMuted
                
                    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                }

                GridLayout {
                    Layout.fillWidth: true
                    columns: 2
                    rowSpacing: 8
                    columnSpacing: 20
                    visible: vm.hasMediaInfo

                    Text { font.family: theme.fontFamily; text: "Caminho do Arquivo:"; color: theme.textMuted; font.pixelSize: 11 
                        Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                    }
                    Text { font.family: theme.fontFamily; text: vm.mediaFilePath; color: theme.textPrimary; font.pixelSize: 11; Layout.fillWidth: true; elide: Text.ElideMiddle 
                        Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                    }

                    Text { font.family: theme.fontFamily; text: "Formato do Container:"; color: theme.textMuted; font.pixelSize: 11 
                        Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                    }
                    Text { font.family: theme.fontFamily; text: vm.mediaFormat; color: theme.textPrimary; font.pixelSize: 11 
                        Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                    }

                    Text { font.family: theme.fontFamily; text: "Duração Total:"; color: theme.textMuted; font.pixelSize: 11 
                        Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                    }
                    Text { text: vm.mediaDuration; color: theme.textPrimary; font.family: "Consolas"; font.pixelSize: 11; font.bold: true 
                        Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                    }

                    Text { font.family: theme.fontFamily; text: "Resolução de Vídeo:"; color: theme.textMuted; font.pixelSize: 11 
                        Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                    }
                    Text { text: vm.mediaResolution; color: theme.textPrimary; font.family: "Consolas"; font.pixelSize: 11; font.bold: true 
                        Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                    }

                    Text { font.family: theme.fontFamily; text: "Codec de Vídeo:"; color: theme.textMuted; font.pixelSize: 11 
                        Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                    }
                    Text { font.family: theme.fontFamily; text: vm.mediaVideoCodec; color: theme.textPrimary; font.pixelSize: 11 
                        Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                    }

                    Text { font.family: theme.fontFamily; text: "Taxa de Quadros (FPS):"; color: theme.textMuted; font.pixelSize: 11 
                        Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                    }
                    Text { text: vm.mediaFps; color: theme.textPrimary; font.family: "Consolas"; font.pixelSize: 11 
                        Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                    }

                    Text { font.family: theme.fontFamily; text: "Colorimetria & Gama:"; color: theme.textMuted; font.pixelSize: 11 
                        Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                    }
                    Text { font.family: theme.fontFamily; text: vm.mediaColor; color: theme.textPrimary; font.pixelSize: 11 
                        Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                    }

                    Text { font.family: theme.fontFamily; text: "Áudio & Canais:"; color: theme.textMuted; font.pixelSize: 11 
                        Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                    }
                    Text { font.family: theme.fontFamily; text: vm.mediaAudioCodec; color: theme.textPrimary; font.pixelSize: 11 
                        Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                    }
                }

                Item { Layout.fillHeight: true }
            }
        
            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
            Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
        }
    }

    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
}
