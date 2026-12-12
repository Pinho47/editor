// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import ".." as Ui
import "../controls" as Controls

Rectangle {
    id: root
    objectName: "mediaBinPanel"
    readonly property QtObject theme: Ui.Theme
    color: theme.panelBackground
    radius: theme.panelRadius
    border.color: theme.border
    border.width: 1

     
     
    property string statusWarning: ""
    property string searchQuery: ""
    property var filteredAssets: []
    property bool mediaDropActive: false
    onSearchQueryChanged: {
        if (searchQuery.trim() === "") {
            searchDebounce.stop();
            refreshAssetFilter();
        } else {
            searchDebounce.restart();
        }
    }

    Timer {
        id: searchDebounce
        interval: 120
        onTriggered: root.refreshAssetFilter()
    }

    function hasLocalFileUrl(urls) {
        if (!urls || typeof urls.length !== "number") return false;
        for (let i = 0; i < urls.length; ++i) {
            if (String(urls[i]).toLowerCase().indexOf("file:") === 0) return true;
        }
        return false;
    }

    function importDroppedMedia(urls) {
        if (!urls || typeof urls.length !== "number") return 0;
        let importedCount = 0;
        for (let i = 0; i < urls.length; ++i) {
            const fileUrl = String(urls[i]);
            if (fileUrl.toLowerCase().indexOf("file:") !== 0) continue;
            projectVm.importMediaAsync(fileUrl);
            ++importedCount;
        }
        return importedCount;
    }

    function refreshAssetFilter() {
        searchDebounce.stop();
        var query = root.searchQuery.trim().toLowerCase();
        var allAssets = projectVm.assets;
        if (query === "") {
            root.filteredAssets = allAssets;
            return;
        }
        root.filteredAssets = allAssets.filter(function(asset) {
            return String(asset.name || "").toLowerCase().indexOf(query) >= 0
                || String(asset.codec || "").toLowerCase().indexOf(query) >= 0
                || String(asset.resolution || "").toLowerCase().indexOf(query) >= 0;
        });
    }

    function focusSearch() {
        searchInput.forceActiveFocus();
        searchInput.selectAll();
    }

    Component.onCompleted: refreshAssetFilter()

    function insertAsset(asset) {
        var ti = asset.hasVideo ? projectVm.firstAvailableTrackIndex(true)
                                 : projectVm.firstAvailableTrackIndex(false);
        if (ti < 0) ti = projectVm.firstAvailableTrackIndex(true);
        if (ti >= 0) {
            projectVm.addClip(asset.id, ti, projectVm.currentPositionSeconds);
        }
    }

    Timer {
        id: statusWarningTimer
        interval: 3500
        repeat: false
        onTriggered: root.statusWarning = ""
    }

    Connections {
        target: projectVm
        function onAssetsChanged() {
            root.refreshAssetFilter();
        }
        function onStatusMessageChanged() {
            var msg = projectVm.statusMessage;
            if (msg !== undefined && msg !== null && /erro|falha|impossível|não foi possível/i.test(msg)) {
                root.statusWarning = msg;
                statusWarningTimer.restart();
            }
        }
    }

    Shortcut {
        sequence: "Ctrl+I"
        enabled: root.enabled && root.visible
        context: Qt.WindowShortcut
        onActivated: importDialog.open()
    }

    FileDialog {
        id: importDialog
        objectName: "mediaImportDialog"
        title: "Importar Mídia para o Projeto"
        nameFilters: [
            "Arquivos Multimídia (*.mp4 *.mov *.mkv *.webm *.avi *.wav *.mp3 *.aac *.flac *.y4m *.png *.jpg *.jpeg *.bmp *.webp *.gif *.tif *.tiff)",
            "Todos os arquivos (*.*)"
        ]
        onAccepted: {
            projectVm.importMediaAsync(selectedFile)
        }
    }

    property string relinkAssetId: ""
    FileDialog {
        id: relinkDialog
        objectName: "mediaRelinkDialog"
        title: "Localizar mídia ausente"
        nameFilters: importDialog.nameFilters
        onAccepted: {
            if (root.relinkAssetId !== "") projectVm.relinkAsset(root.relinkAssetId, selectedFile)
            root.relinkAssetId = ""
        }
        onRejected: root.relinkAssetId = ""
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: theme.panelPadding
        spacing: 14

        RowLayout {
            Layout.fillWidth: true
            spacing: 14

            Text { font.family: theme.fontFamily;
                text: "Mídia"
                font.pixelSize: theme.titleSize
                font.bold: true
                font.letterSpacing: 0
                color: theme.textPrimary
            
                Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
            }

            Rectangle {
                implicitHeight: 18
                implicitWidth: countText.implicitWidth + 10
                radius: 9
                color: theme.controlBackground
                border.color: theme.border
                border.width: 1

                Text { font.family: theme.fontFamily;
                    id: countText
                    anchors.centerIn: parent
                    text: root.searchQuery === ""
                          ? projectVm.assets.length
                          : assetView.count + "/" + projectVm.assets.length
                    font.pixelSize: 11
                    font.bold: true
                    color: theme.textMuted
                
                    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                }
            
                Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
            }

            Item { Layout.fillWidth: true }

            Controls.DesignButton {
                objectName: "mediaBinImportButton"
                text: "Importar"
                iconName: "plus"
                primary: true
                onClicked: importDialog.open()
            }
        }

        Rectangle {
            Layout.fillWidth: true
            height: 1
            color: theme.controlBackground
        
            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
        }

        TextField {
            id: searchInput
            objectName: "mediaSearchInput"
            Layout.fillWidth: true
            implicitHeight: 30
            leftPadding: 10
            color: theme.textPrimary
            placeholderText: "Buscar mídia"
            placeholderTextColor: theme.textMuted
            font.pixelSize: theme.bodySize
            selectByMouse: true
            background: Rectangle {
                color: theme.controlBackground
                border.color: searchInput.activeFocus ? theme.focusColor : theme.controlBorder
                border.width: 1
                radius: theme.smallRadius
            
                Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
            }
            onTextChanged: {
                if (root.searchQuery !== text) {
                    root.searchQuery = text;
                }
            }
        
            selectionColor: theme.selectedSurface
            selectedTextColor: theme.textPrimary
        }

        Text { font.family: theme.fontFamily;
            visible: root.statusWarning !== ""
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Layout.preferredWidth: 0
            text: root.statusWarning
            wrapMode: Text.Wrap
            font.pixelSize: 11
            color: theme.warning
            maximumLineCount: 2
        
            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
        }

        ListView {
            id: assetView
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: root.filteredAssets
            spacing: 14

            delegate: Rectangle {
                id: assetCard
                objectName: "mediaAssetCard"
                width: assetView.width
                height: 108
                color: assetHover.hovered ? theme.panelHeader : theme.panelBackground
                border.color: assetHover.hovered ? theme.borderStrong : theme.border
                border.width: 1
                radius: theme.panelRadius
                property string metadataLine:
                    (typeof modelData.duration === "number" ? modelData.duration.toFixed(1) + "s" : modelData.duration) +
                    "  \u2022  " + modelData.resolution + "  \u2022  " + modelData.codec
                property string fullDetailsTooltipText: modelData.name + "\n" + metadataLine
                property bool cardHoverActive: assetHover.hovered
                property bool infoHoverActive: assetInfoHover.hovered
                property bool fullDetailsTooltipRequested:
                    assetHover.hovered && (assetNameText.truncated || assetMetadataText.truncated)

                ToolTip.visible: fullDetailsTooltipRequested
                ToolTip.text: fullDetailsTooltipText
                ToolTip.delay: 500

                HoverHandler {
                    id: assetHover
                    objectName: "mediaAssetCardHover"
                }

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 12
                    spacing: 14
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 14
                        Item {
                            property string thumbnailAssetId: modelData.id
                            onThumbnailAssetIdChanged: Qt.callLater(function() { projectVm.requestMediaThumbnail(thumbnailAssetId); })
                            Layout.preferredWidth: thumbnail.status === Image.Ready ? 48 : 24
                            Layout.preferredHeight: 28
                            Image {
                                id: thumbnail; anchors.fill: parent
                                source: projectVm.mediaThumbnails[modelData.id] || ""
                                asynchronous: true; fillMode: Image.PreserveAspectFit; sourceSize: Qt.size(96,54)
                            }
                            Controls.DesignIcon {
                                anchors.centerIn: parent; visible: thumbnail.status !== Image.Ready
                                name: modelData.hasVideo ? "video" : "audio"; color: theme.textSecondary; width: 24; height: 24
                            }
                        }
                        ColumnLayout {
                            Layout.fillWidth: true; Layout.minimumWidth: 0
                            HoverHandler { id: assetInfoHover; objectName: "mediaAssetInfoHover" }
                            Text {
                                id: assetNameText
                                objectName: "mediaAssetNameText"
                                Layout.fillWidth: true
                                text: modelData.name
                                font.family: theme.fontFamily; font.pixelSize: 11; font.weight: Font.DemiBold
                                color: theme.textPrimary
                                wrapMode: Text.WrapAnywhere
                                maximumLineCount: 2
                                elide: Text.ElideRight
                            
                                Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                            }
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        Text {
                            id: assetMetadataText
                            objectName: "mediaAssetMetadataText"
                            Layout.fillWidth: true; Layout.minimumWidth: 0
                            text: modelData.missing === true ? "Mídia ausente"
                                  : (typeof modelData.duration === "number" ? modelData.duration.toFixed(1) + " s" : modelData.duration) + " · " + modelData.resolution
                            font.family: theme.fontFamily; font.pixelSize: 11
                            color: modelData.missing === true ? theme.danger : theme.textSecondary
                            elide: Text.ElideRight
                        
                            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                        }
                        Controls.DesignButton {
                            objectName: "mediaBinRelinkAssetButton"
                            visible: modelData.missing === true
                            text: "Localizar…"
                            tooltip: "Arquivo não encontrado: escolha o novo local"
                            onClicked: { root.relinkAssetId = modelData.id; relinkDialog.open() }
                        }
                        Controls.DesignButton {
                            objectName: "mediaBinRemoveAssetButton"
                            iconName: "delete"
                            tooltip: "Remover da biblioteca"
                            implicitWidth: 36
                            onClicked: projectVm.removeAsset(modelData.id)
                        }
                        Controls.DesignButton {
                            objectName: "mediaBinInsertAssetButton"
                            iconName: "plus"
                            tooltip: "Inserir na timeline"
                            implicitWidth: 36
                            enabled: modelData.missing !== true
                            onClicked: root.insertAsset(modelData)
                        }
                    }
                }
            
                Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
            }

            ColumnLayout {
                width: Math.max(0, assetView.width - 16)
                anchors.centerIn: parent
                visible: assetView.count === 0
                spacing: 14

                Rectangle {
                    Layout.alignment: Qt.AlignHCenter
                    width: 44
                    height: 44
                    color: theme.controlBackground
                    border.color: theme.border
                    border.width: 1
                    radius: 8

                    Canvas {
                            property color paletteForeground: theme.textPrimary
                            onPaletteForegroundChanged: requestPaint()
                        anchors.centerIn: parent
                        width: 20
                        height: 20
                        onPaint: {
                            var ctx = getContext("2d");
                            ctx.reset();
                            ctx.strokeStyle = theme.borderStrong;
                            ctx.lineWidth = 1.5;

                            ctx.strokeRect(2, 5, 16, 12);
                            ctx.beginPath();
                            ctx.moveTo(2, 5);
                            ctx.lineTo(7, 2);
                            ctx.lineTo(12, 2);
                            ctx.lineTo(14, 5);
                            ctx.stroke();
                        }
                    }
                
                    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                    Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                }

                Text { font.family: theme.fontFamily;
                    Layout.alignment: Qt.AlignHCenter
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: projectVm.assets.length === 0
                          ? "Seu próximo vídeo começa aqui\nImporte ou arraste seus arquivos para este painel"
                          : "Nenhum resultado\nTente outro termo ou limpe a busca"
                    color: theme.textMuted
                    font.pixelSize: theme.bodySize
                    horizontalAlignment: Text.AlignHCenter
                    lineHeight: 1.3
                
                    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                }
            }
        }
    }

    DropArea {
        id: mediaDropArea
        objectName: "mediaDropArea"
        anchors.fill: parent
        z: 10

        onEntered: function(drag) {
            root.mediaDropActive = root.hasLocalFileUrl(drag.urls);
            drag.accepted = root.mediaDropActive;
        }
        onPositionChanged: function(drag) {
            root.mediaDropActive = root.hasLocalFileUrl(drag.urls);
            drag.accepted = root.mediaDropActive;
        }
        onExited: root.mediaDropActive = false
        onDropped: function(drop) {
            root.mediaDropActive = false;
            const importedCount = root.importDroppedMedia(drop.urls);
            if (importedCount > 0) drop.acceptProposedAction();
            else drop.accepted = false;
        }
    }

    Rectangle {
        objectName: "mediaDropOverlay"
        anchors.fill: parent
        z: 11
        visible: root.mediaDropActive
        enabled: false
        radius: 6
        color: theme.panelHeader
        opacity: 0.96
        border.color: theme.focusColor
        border.width: 2

        Text {
            anchors.centerIn: parent
            text: "Solte os arquivos para importar"
            color: theme.textPrimary
            font.family: theme.fontFamily
            font.pixelSize: 13
            font.weight: Font.DemiBold
        
            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
        }
    
        Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
        Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
    }

    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
    Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
}


