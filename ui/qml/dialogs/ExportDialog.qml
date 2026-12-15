// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import Editor.Diagnostic 1.0
import ".." as Ui
import "../controls"
import "../controls" as Controls

Dialog {
    id: root
    objectName: "exportDialog"
    readonly property QtObject theme: Ui.Theme
    title: "Exportar Vídeo"
    modal: true
    width: Math.min(540, parent ? Math.max(320, parent.width - 24) : 540)
    height: Math.min(600, parent ? Math.max(400, parent.height - 24) : 580)
    anchors.centerIn: parent

     
    property string lastExportResult: ""
    property bool exportCompleted: false
    property string lastExportOptionsKey: ""
    readonly property bool exportFailed: !projectVm.isExporting && !exportCompleted && lastExportResult !== ""
    readonly property bool canRetryOnCpu: projectVm.exportCanRetryOnCpu
        && encoderCombo.currentIndex > 0 && encoderCombo.currentIndex < 4
        && root.encoderAvailable(4, codecCombo.currentIndex)
        && lastExportOptionsKey === JSON.stringify(selectedExportOptions())

    function selectedExportOptions() {
        const resolution = resCombo.options[resCombo.currentIndex];
        return {
            path: filePathField.text.trim(),
            width: resolution ? resolution.w : 0,
            height: resolution ? resolution.h : 0,
            fps: fpsCombo.rates[fpsCombo.currentIndex],
            bitrate: [8, 12, 16, 25, 50, 100, 200, 300, 500][bitrateCombo.currentIndex],
            codec: ["h264", "hevc", "av1"][codecCombo.currentIndex],
            encoder: ["auto", "nvidia", "amd", "intel", "software"][encoderCombo.currentIndex],
            audioBitrate: [64, 96, 128, 160, 192, 256, 320][audioBitrateCombo.currentIndex],
            audioSampleRate: [44100, 48000, 96000][audioSampleRateCombo.currentIndex],
            audioChannels: audioChannelsCombo.currentIndex === 0 ? 1 : 2
        };
    }

    function startSelectedExport(useCpu) {
        if (useCpu) encoderCombo.currentIndex = 4;
        const options = selectedExportOptions();
        lastExportOptionsKey = JSON.stringify(options);
        projectVm.startExportWithOptions(options.path, options.width, options.height,
            options.fps, options.bitrate, options.codec, options.encoder,
            options.audioBitrate, options.audioSampleRate, options.audioChannels);
    }

    function formatExportDuration(seconds) {
        const rounded = Math.max(0, Math.round(seconds * 10) / 10);
        if (rounded < 60) return rounded.toFixed(1).replace(".", ",") + " s";
        const total = Math.floor(rounded);
        const hours = Math.floor(total / 3600);
        const minutes = Math.floor((total % 3600) / 60);
        const secs = (total % 60).toString().padStart(2, "0");
        return hours > 0 ? hours + " h " + minutes.toString().padStart(2, "0") + " min " + secs + " s"
                         : minutes + " min " + secs + " s";
    }

    function codecKey(index) {
        if (index === 1) return "HEVC";
        if (index === 2) return "AV1";
        return "H.264";
    }

    function resolutionOptions() {
        const evenize = (v) => Math.max(2, Math.floor(v / 2) * 2);
        const sw = evenize(projectVm.projectWidth);
        const sh = evenize(projectVm.projectHeight);
        const options = [{ label: sw + " x " + sh + " (Projeto)", w: sw, h: sh }];
        if (evenize(sw / 2) !== sw || evenize(sh / 2) !== sh) {
            const hw = evenize(sw / 2), hh = evenize(sh / 2);
            options.push({ label: hw + " x " + hh + " (Metade)", w: hw, h: hh });
        }
        const landscape = sw > sh;
        const ratio = sw / sh;
        if (landscape && Math.abs(ratio - 16 / 9) < 0.01) {
            options.push({ label: "3840 x 2160 (4K UHD)", w: 3840, h: 2160 });
            options.push({ label: "1920 x 1080 (Full HD)", w: 1920, h: 1080 });
            options.push({ label: "1280 x 720 (HD 720p)", w: 1280, h: 720 });
        }
        return options;
    }

    function hasEncoderForBackend(codecIndex, backendName) {
        let vm = encoderCapabilitiesLoader.item;
        if (!vm) return false;
        let caps = vm.encoderCapabilities;
        for (let i = 0; i < caps.length; ++i) {
            let cap = caps[i];
            if (cap.codec === codecKey(codecIndex)
                    && cap.backend.indexOf(backendName) === 0
                    && cap.available) {
                return true;
            }
        }
        return false;
    }

    function codecAvailable(codecIndex) {
        let vm = encoderCapabilitiesLoader.item;
        if (!vm || vm.isRefreshing) return false;
        let caps = vm.encoderCapabilities;
        for (let i = 0; i < caps.length; ++i) {
            if (caps[i].codec === codecKey(codecIndex) && caps[i].available) return true;
        }
        return false;
    }

    function encoderAvailable(encoderIndex, codecIndex) {
        if (encoderIndex === 0) return codecAvailable(codecIndex);
        if (encoderIndex === 1) return hasEncoderForBackend(codecIndex, "NVIDIA NVENC");
        if (encoderIndex === 2) return hasEncoderForBackend(codecIndex, "AMD AMF");
        if (encoderIndex === 3) return hasEncoderForBackend(codecIndex, "Intel Quick Sync");
        if (encoderIndex === 4) return hasEncoderForBackend(codecIndex, "Software (CPU)");
        return false;
    }

    function encoderLabel(index) {
        let names = ["Automático (recomendado)", "NVIDIA NVENC", "AMD AMF",
                     "Intel Quick Sync", "Software (CPU)"];
        return index > 0 && !encoderAvailable(index, codecCombo.currentIndex)
               ? names[index] + " · indisponível" : names[index];
    }

    Loader {
        id: encoderCapabilitiesLoader
        objectName: "encoderCapabilitiesLoader"
        active: root.visible
        sourceComponent: Component { DiagnosticViewModel { } }
        onLoaded: {
            if (!root.encoderAvailable(encoderCombo.currentIndex, codecCombo.currentIndex)) {
                encoderCombo.currentIndex = 0;
            }
        }
    }

    onVisibleChanged: {
        if (visible) {
            root.lastExportResult = "";
            root.exportCompleted = false;
            root.lastExportOptionsKey = "";

            let br = projectVm.projectBitrateMbps;
            if (br <= 8) bitrateCombo.currentIndex = 0;
            else if (br <= 12) bitrateCombo.currentIndex = 1;
            else if (br <= 16) bitrateCombo.currentIndex = 2;
            else if (br <= 25) bitrateCombo.currentIndex = 3;
            else if (br <= 50) bitrateCombo.currentIndex = 4;
            else if (br <= 100) bitrateCombo.currentIndex = 5;
            else if (br <= 200) bitrateCombo.currentIndex = 6;
            else if (br <= 300) bitrateCombo.currentIndex = 7;
            else bitrateCombo.currentIndex = 8;

            resCombo.currentIndex = 0;

             
            fpsCombo.currentIndex = 3;
            if (projectVm.projectFps === 60) fpsCombo.currentIndex = 1;
            else if (projectVm.projectFps === 24) fpsCombo.currentIndex = 2;
            else if (projectVm.projectFps === 30) fpsCombo.currentIndex = 0;
        }
    }

    Connections {
        target: projectVm
        function onExportProgressChanged() {
            if (projectVm.isExporting) {
                root.exportCompleted = false;
                root.lastExportResult = "";
            }
        }
        function onExportFinished(ok, msg) {
            root.exportCompleted = ok;
            root.lastExportResult = (ok ? "Concluído: " : "Falha: ") + msg;
        }
    }

    background: Rectangle {
        color: theme.panelHeader
        border.color: theme.controlBorder
        border.width: 1
        radius: 4
    
        Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
        Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
    }

    header: Rectangle {
        height: 56 + (root.exportFailed ? exportErrorLabel.implicitHeight + 24 : 0)
        color: theme.surfaceHover
        border.color: theme.controlBorder
        border.width: 1

        RowLayout {
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right
            height: 56
            anchors.leftMargin: 16
            anchors.rightMargin: 16

            Text { font.family: theme.fontFamily;
                text: "Exportar vídeo"
                color: theme.textPrimary
                font.bold: true
                font.pixelSize: 11
                font.letterSpacing: 0
            
                Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
            }

            Item { Layout.fillWidth: true
                        Layout.minimumWidth: 0 }

            Text { font.family: theme.fontFamily;
                text: "MP4 · H.264, HEVC ou AV1 · AAC"
                color: theme.textMuted
                font.pixelSize: 11
                font.bold: true
            
                Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
            }
        }

        Text {
            id: exportErrorLabel
            objectName: "exportErrorLabel"
            visible: root.exportFailed
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.leftMargin: 16
            anchors.rightMargin: 16
            anchors.topMargin: 68
            text: root.lastExportResult
            wrapMode: Text.Wrap
            font.family: theme.fontFamily
            font.pixelSize: 11
            color: theme.danger
        }
    
        Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
        Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
    }

    FileDialog {
        id: saveFileDialog
        objectName: "exportSaveFileDialog"
        title: "Salvar Vídeo Exportado Como"
        fileMode: FileDialog.SaveFile
        nameFilters: ["Vídeo MP4 (*.mp4)"]
        defaultSuffix: "mp4"
        onAccepted: {
            filePathField.text = projectVm.toLocalPath(selectedFile);
        }
    }

    contentItem: ScrollView {
        id: exportScroll
        objectName: "exportSettingsScroll"
        clip: true
        contentWidth: availableWidth
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
    ColumnLayout {
        width: Math.max(0, exportScroll.availableWidth - 32)
        x: 16
        spacing: 14

        ColumnLayout {
            Layout.fillWidth: true
                        Layout.minimumWidth: 0
            spacing: 6

            Text { font.family: theme.fontFamily;
                text: "Arquivo de destino"
                color: theme.textMuted
                font.pixelSize: 11
                font.bold: true
                font.letterSpacing: 0
            
                Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
            }

            RowLayout {
                Layout.fillWidth: true
                        Layout.minimumWidth: 0
                spacing: 8

                TextField {
                    id: filePathField
                    objectName: "exportFilePathField"
                    enabled: !projectVm.isExporting && !root.exportCompleted
                    Layout.fillWidth: true
                        Layout.minimumWidth: 0
                    placeholderText: "Caminho de saída (ex: C:/Users/video_final.mp4)"
                    placeholderTextColor: theme.textMuted
                    color: theme.textPrimary
                    font.pixelSize: 11
                    background: Rectangle {
                        color: theme.appBackground
                        border.color: filePathField.activeFocus ? theme.textPrimary : theme.border
                        border.width: 1
                        radius: 2
                    
                        Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                        Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                    }
                
                    selectionColor: theme.selectedSurface
                    selectedTextColor: theme.textPrimary
                }

                Controls.DesignButton {
                    text: "Procurar..."
                    enabled: !projectVm.isExporting && !root.exportCompleted
                    implicitHeight: 36
                    onClicked: saveFileDialog.open()
                    
                    
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
                        Layout.minimumWidth: 0
            height: 1
            color: theme.border
        
            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
        }

        GridLayout {
            enabled: !projectVm.isExporting && !root.exportCompleted
            Layout.fillWidth: true
                        Layout.minimumWidth: 0
            columns: width >= 420 ? 2 : 1
            rowSpacing: 10
            columnSpacing: 14

            Text { font.family: theme.fontFamily; text: "Resolução:"; color: theme.textSecondary; font.pixelSize: 11
                Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
            }
            ThemeComboBox {
                id: resCombo
                objectName: "exportResolutionCombo"
                Layout.fillWidth: true
                        Layout.minimumWidth: 0
                property var options: root.resolutionOptions()
                model: options.map(function(o) { return o.label; })
                currentIndex: 0
            }

            Text { font.family: theme.fontFamily; text: "Taxa de Quadros:"; color: theme.textSecondary; font.pixelSize: 11 
                Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
            }
            ThemeComboBox {
                id: fpsCombo
                objectName: "exportFpsCombo"
                Layout.fillWidth: true
                        Layout.minimumWidth: 0
                property var rates: [30, 60, 24, projectVm.projectFps, 25, 50, 24000/1001, 30000/1001, 60000/1001]
                model: ["30 fps (Padrão)", "60 fps (Fluido)", "24 fps (Cinema)",
                        projectVm.projectFps.toFixed(3).replace(/\.?0+$/, "") + " fps (Projeto)",
                        "25 fps", "50 fps", "23,976 fps", "29,970 fps", "59,940 fps"]
                currentIndex: 0
            }

            Text { font.family: theme.fontFamily; text: "Taxa de Bits:"; color: theme.textSecondary; font.pixelSize: 11 
                Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
            }
            ThemeComboBox {
                id: bitrateCombo
                objectName: "exportBitrateCombo"
                Layout.fillWidth: true
                        Layout.minimumWidth: 0
                model: ["8 Mbps (Econômico)", "12 Mbps (Padrão)", "16 Mbps (Alta Qualidade)",
                        "25 Mbps (Master)", "50 Mbps (Muito Alta)", "100 Mbps (Ultra)",
                        "200 Mbps (Extrema)", "300 Mbps (Altíssima)", "500 Mbps (Qualidade Máxima)"]
                currentIndex: 4
            }
            Text {
                Layout.columnSpan: parent.columns
                Layout.fillWidth: true
                visible: true
                wrapMode: Text.Wrap
                color: theme.textSecondary
                font.family: theme.fontFamily; font.pixelSize: 10
                text: "Taxa alvo variável, até 500 Mbps: o valor medido depende do conteúdo e do encoder. Aumentar a taxa não recupera detalhes ausentes na mídia original. Se a GPU recusar a configuração, selecione Software."
            }

            Text { font.family: theme.fontFamily; text: "Codec de Vídeo:"; color: theme.textSecondary; font.pixelSize: 11 
                Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
            }
            ThemeComboBox {
                id: codecCombo
                objectName: "exportCodecCombo"
                Layout.fillWidth: true
                        Layout.minimumWidth: 0
                model: ["H.264 (compatível)", "HEVC / H.265 (eficiente)", "AV1 (condicional ao hardware)"]
                currentIndex: 0
                optionEnabledProvider: function(index) { return root.codecAvailable(index); }
                optionTextProvider: function(index) {
                    return root.codecAvailable(index) ? codecCombo.textAt(index)
                        : codecCombo.textAt(index) + " · indisponível";
                }
                onActivated: function(index) {
                    if (!root.encoderAvailable(encoderCombo.currentIndex, index)) {
                        encoderCombo.currentIndex = 0;
                    }
                }
            }

            Text { font.family: theme.fontFamily; text: "Encoder (GPU):"; color: theme.textSecondary; font.pixelSize: 11 
                Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
            }
            ThemeComboBox {
                id: encoderCombo
                objectName: "exportEncoderCombo"
                Layout.fillWidth: true
                        Layout.minimumWidth: 0
                model: ["Automático (recomendado)", "NVIDIA NVENC", "AMD AMF", "Intel Quick Sync", "Software (CPU)"]
                currentIndex: 0
                optionEnabledProvider: function(index) {
                    return root.encoderAvailable(index, codecCombo.currentIndex);
                }
                optionTextProvider: function(index) { return root.encoderLabel(index); }
            }

            Text {
                text: "Áudio (AAC)"
                Layout.columnSpan: parent.columns
                Layout.fillWidth: true
                Layout.topMargin: 8
                color: theme.textPrimary
                font.family: theme.fontFamily
                font.pixelSize: 11
                font.bold: true
            }
            Text {
                text: "Taxa de bits do áudio:"
                color: theme.textSecondary
                font.family: theme.fontFamily
                font.pixelSize: 11
            }
            ThemeComboBox {
                id: audioBitrateCombo
                objectName: "exportAudioBitrateCombo"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                model: ["64 kbps", "96 kbps", "128 kbps", "160 kbps", "192 kbps (padrão)", "256 kbps", "320 kbps"]
                currentIndex: 4
                optionEnabledProvider: function(index) { return index < 6 || !audioChannelsCombo || audioChannelsCombo.currentIndex === 1; }
            }
            Text {
                text: "Frequência de amostragem:"
                color: theme.textSecondary
                font.family: theme.fontFamily
                font.pixelSize: 11
            }
            ThemeComboBox {
                id: audioSampleRateCombo
                objectName: "exportAudioSampleRateCombo"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                model: ["44,1 kHz", "48 kHz (padrão)", "96 kHz"]
                currentIndex: 1
            }
            Text {
                text: "Canais:"
                color: theme.textSecondary
                font.family: theme.fontFamily
                font.pixelSize: 11
            }
            ThemeComboBox {
                id: audioChannelsCombo
                objectName: "exportAudioChannelsCombo"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                model: ["Mono", "Estéreo"]
                currentIndex: 1
                onCurrentIndexChanged: {
                    if (currentIndex === 0 && audioBitrateCombo && audioBitrateCombo.currentIndex === 6)
                        audioBitrateCombo.currentIndex = 5;
                }
            }
            Text {
                Layout.columnSpan: parent.columns
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: theme.textMuted
                font.family: theme.fontFamily
                font.pixelSize: 10
                text: "Padrão: 192 kbps · 48 kHz · estéreo. Em mono, a taxa máxima é 256 kbps."
            }
        }

        Text { font.family: theme.fontFamily;
            Layout.fillWidth: true
                        Layout.minimumWidth: 0
            wrapMode: Text.WordWrap
            text: encoderCapabilitiesLoader.item && encoderCapabilitiesLoader.item.isRefreshing
                  ? "Verificando os encoders disponíveis..."
                  : !root.encoderAvailable(encoderCombo.currentIndex, codecCombo.currentIndex)
                  ? "Este encoder não está disponível para o codec selecionado neste computador."
                  : "Automático tenta os encoders compatíveis e depois a CPU. A lista de GPU e codecs mostra a disponibilidade detectada."
            color: !root.encoderAvailable(encoderCombo.currentIndex, codecCombo.currentIndex)
                   ? theme.warning : theme.textMuted
            font.pixelSize: 11
        
            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
        }

        Item { Layout.fillWidth: true; implicitHeight: 4 }
    }
    }
    footer: Item {
        implicitHeight: footerColumn.implicitHeight + 24

        ColumnLayout {
            id: footerColumn
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 12
            spacing: 10

            // Fica no rodapé fixo (fora da rolagem) para estar sempre visível durante a exportação.
            ColumnLayout {
                objectName: "exportProgressSection"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                spacing: 6
                visible: projectVm.isExporting || root.exportCompleted

                RowLayout {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    Text { font.family: theme.fontFamily;
                        objectName: "exportStatusLabel"
                        text: projectVm.exportStatus
                        color: theme.textPrimary
                        font.pixelSize: 11
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        elide: Text.ElideRight
                    }
                    Text { font.family: theme.fontFamily;
                        objectName: "exportPercentLabel"
                        text: Math.floor(projectVm.exportProgress * 100) + "%"
                        color: theme.textPrimary
                        font.pixelSize: 12
                        font.bold: true
                    }
                }

                Rectangle {
                    objectName: "exportProgressBar"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    height: 8
                    color: theme.surfaceHover
                    border.color: theme.controlBorder
                    border.width: 1
                    radius: 4
                    clip: true

                    Rectangle {
                        width: parent.width * Math.min(1.0, Math.max(0.0, projectVm.exportProgress))
                        height: parent.height
                        color: theme.textPrimary
                        radius: 4
                        Behavior on width { enabled: theme.animationsEnabled; NumberAnimation { duration: 120 } }
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    visible: projectVm.isExporting
                    Text { font.family: theme.fontFamily;
                        objectName: "exportTimingLabel"
                        text: "Decorrido: " + root.formatExportDuration(projectVm.exportElapsedSeconds)
                        color: theme.textSecondary
                        font.pixelSize: 11
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        elide: Text.ElideRight
                    }
                    Text { font.family: theme.fontFamily;
                        objectName: "exportRemainingLabel"
                        text: projectVm.exportRemainingSeconds < 0
                              ? "Calculando tempo restante..."
                              : "Restante: ~" + root.formatExportDuration(projectVm.exportRemainingSeconds)
                                + (projectVm.exportFramesPerSecond > 0
                                   ? " · " + projectVm.exportFramesPerSecond.toFixed(1).replace(".", ",") + " qps" : "")
                        color: theme.textPrimary
                        font.pixelSize: 11
                        font.bold: true
                    }
                }
            }

            Text {
                id: exportElapsedLabel
                objectName: "exportElapsedLabel"
                visible: root.lastExportResult !== "" && !projectVm.isExporting
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                wrapMode: Text.WordWrap
                text: "Tempo de exportação: " + root.formatExportDuration(projectVm.exportElapsedSeconds)
                font.family: theme.fontFamily
                font.pixelSize: 11
                color: theme.textPrimary
            }

            Text { font.family: theme.fontFamily;
                visible: root.exportCompleted && root.lastExportResult !== ""
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                wrapMode: Text.WordWrap
                text: root.lastExportResult
                color: theme.textSecondary
                font.pixelSize: 11
            }

            RowLayout {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                spacing: 10

            Item { Layout.fillWidth: true
                        Layout.minimumWidth: 0 }

            Controls.DesignButton {
                text: "Fechar"
                objectName: "closeExportDialogButton"
                implicitWidth: 80
                implicitHeight: 36
                enabled: !projectVm.isExporting
                onClicked: root.close()
                
                
            }

            Controls.DesignButton {
                id: cancelBtn
                text: "Cancelar"
                implicitWidth: 90
                implicitHeight: 36
                visible: projectVm.isExporting
                enabled: projectVm.isExporting
                onClicked: projectVm.cancelExport()
                
                
            }

            Controls.DesignButton {
                id: exportBtn
                primary: true
                objectName: "startExportButton"
                visible: !root.exportCompleted
                text: projectVm.isExporting ? "Exportando..." : root.canRetryOnCpu ? "Tentar por CPU" : "Iniciar Exportação"
                implicitWidth: 188
                implicitHeight: 36
                enabled: !projectVm.isExporting
                         && filePathField.text.trim().length > 0
                         && root.codecAvailable(codecCombo.currentIndex)
                         && root.encoderAvailable(encoderCombo.currentIndex, codecCombo.currentIndex)
                onClicked: root.startSelectedExport(root.canRetryOnCpu)
                
                
            }
            Controls.DesignButton {
                objectName: "showExportFolderButton"
                primary: true
                text: "Visualizar na pasta"
                implicitWidth: 188
                implicitHeight: 36
                visible: root.exportCompleted
                enabled: !projectVm.isExporting
                onClicked: {
                    if (!projectVm.revealExportedFile())
                        root.lastExportResult = "Não foi possível abrir a pasta. Verifique se o arquivo exportado ainda existe.";
                }
            }
            }
        }
    }


    enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: theme.popupDuration; easing.type: Easing.OutCubic } }
    exit: Transition { NumberAnimation { property: "opacity"; from: 1; to: 0; duration: theme.popupDuration; easing.type: Easing.InCubic } }
}
