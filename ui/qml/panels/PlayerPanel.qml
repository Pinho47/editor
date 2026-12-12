// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Editor.Preview 1.0
import ".." as Ui
import "../controls" as Controls

Rectangle {
    id: root
    readonly property QtObject theme: Ui.Theme
    color: theme.panelBackground
    readonly property bool compactTransport: width < 640
    property var timelineController
    property string gpuError: ""
    Component.onCompleted: {
        projectVm.previewPresentationFeedback = true;
        projectVm.previewPresentationActive = gpuPreview.presentationActive;
    }
    Component.onDestruction: projectVm.previewPresentationFeedback = false
    ColumnLayout {
        anchors.fill: parent
        spacing: 0
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 40
            color: theme.panelHeader
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 16; anchors.rightMargin: 16
                spacing: 12
                Text { text: "Prévia"; font.family: theme.fontFamily; font.pixelSize: theme.titleSize; font.weight: Font.DemiBold; color: theme.textPrimary
                    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                }
                Text {
                    visible: root.width > 900 && projectVm.backgroundStatus !== ""
                    Layout.maximumWidth: 240; elide: Text.ElideRight
                    text: projectVm.backgroundStatus
                    font.family: theme.fontFamily; font.pixelSize: 11; color: theme.textMuted
                }
                Item { Layout.fillWidth: true }
                Row {
                    spacing: 8
                    Repeater {
                        model: [{label:"Completa",quality:"full"}, {label:"1/2",quality:"half"}, {label:"1/4",quality:"quarter"}]
                        Controls.DesignButton {
                            required property var modelData
                            objectName: "previewQuality_" + modelData.quality
                            text: modelData.label
                            implicitWidth: modelData.quality === "full" ? 88 : 44
                            leftPadding: 6; rightPadding: 6
                            selected: projectVm.previewQuality === modelData.quality
                            flat: true
                            tooltip: "Resolução da prévia: " + modelData.label
                            onClicked: projectVm.previewQuality = modelData.quality
                        }
                    }
                }
            }
        
            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
        }
        Rectangle {
            Layout.fillWidth: true; Layout.fillHeight: true
            color: theme.previewBackground
            clip: true
            VideoPreviewItem {
                id: gpuPreview
                objectName: "gpuPreview"
                viewModel: projectVm
                anchors.fill: parent
                anchors.margins: 8
                visible: projectVm.totalDurationSeconds > 0
            }
            Connections {
                target: gpuPreview
                function onNativeReadyChanged() {
                    if (typeof smokeMode !== "undefined" && smokeMode) return;
                    if (gpuPreview.nativeReady) {
                        root.gpuError = "";
                        if (projectVm.gpuPreviewEnabled) projectVm.resetPreviewDevice();
                        else projectVm.gpuPreviewEnabled = true;
                    } else if (projectVm.gpuPreviewEnabled) {
                        projectVm.pause();
                        root.gpuError = "Dispositivo da GPU indisponível. Restaure a janela para tentar novamente.";
                    }
                }
                function onRenderingError(message) { projectVm.pause(); root.gpuError = message; }
                function onFramePresented(seconds,serial) { root.gpuError = ""; projectVm.acknowledgePreviewFrame(seconds,serial); }
                function onPresentationActiveChanged() { projectVm.previewPresentationActive = gpuPreview.presentationActive; }
            }
            Rectangle {
                anchors.top: parent.top; anchors.horizontalCenter: parent.horizontalCenter
                width: parent.width - 32; height: gpuErrorText.implicitHeight + 16
                visible: root.gpuError !== ""; z: 10; color: theme.panelBackground
                Text {
                    id: gpuErrorText; anchors.fill: parent; anchors.margins: 8
                    text: root.gpuError; wrapMode: Text.Wrap; color: theme.textPrimary
                    font.family: theme.fontFamily; font.pixelSize: 12
                }
            }
            Item {
                id: textEditor
                objectName: "previewTextEditor"
                anchors.fill: gpuPreview
                visible: gpuPreview.visible
                property var items: {
                    if (projectVm.isPlaying || !projectVm.hasTextClips) return [];
                    projectVm.currentPositionSeconds; projectVm.selectedClipProps;
                    projectVm.timelineRevision; projectVm.projectWidth; projectVm.projectHeight;
                    projectVm.previewQuality;
                    return projectVm.previewTextItems(width, height);
                }
                property var selected: {
                    for (let i = items.length - 1; i >= 0; --i)
                        if (items[i].id === projectVm.selectedClipId) return items[i];
                    return null;
                }
                property var gesture: null
                property real pressX: 0
                property real pressY: 0
                property int corner: -1
                property real pendingX: 0
                property real pendingY: 0
                property real pendingScale: 1
                property bool pending: false

                function flush() {
                    if (!pending) return;
                    pending = false;
                    projectVm.previewTextTransform(pendingX, pendingY, pendingScale);
                }
                function finish(cancel) {
                    if (!gesture) return;
                    if (!cancel) flush();
                    updateTimer.stop(); pending = false;
                    projectVm.finishTextTransform(cancel);
                    gesture = null;
                }
                function handleAt(x, y) {
                    if (!selected) return -1;
                    for (let i = 0; i < 4; ++i) {
                        let hx = selected.x + (i % 2) * selected.width;
                        let hy = selected.y + Math.floor(i / 2) * selected.height;
                        if (Math.abs(x - hx) <= 9 && Math.abs(y - hy) <= 9) return i;
                    }
                    return -1;
                }
                function hitAt(x, y) {
                    for (let i = items.length - 1; i >= 0; --i) {
                        let r = items[i];
                        if (x >= r.x - 5 && x <= r.x + r.width + 5
                                && y >= r.y - 5 && y <= r.y + r.height + 5) return r;
                    }
                    return null;
                }
                Timer { id: updateTimer; interval: 16; repeat: true; onTriggered: textEditor.flush() }
                Rectangle {
                    objectName: "previewTextSelection"
                    visible: !projectVm.isPlaying && textEditor.selected !== null
                    x: textEditor.selected ? textEditor.selected.x : 0
                    y: textEditor.selected ? textEditor.selected.y : 0
                    width: textEditor.selected ? textEditor.selected.width : 0
                    height: textEditor.selected ? textEditor.selected.height : 0
                    color: "transparent"; border.color: theme.previewSelection; border.width: 1
                    Repeater {
                        model: 4
                        Rectangle {
                            required property int index
                            x: (index % 2) * parent.width - 4
                            y: Math.floor(index / 2) * parent.height - 4
                            width: 8; height: 8; radius: 1
                            color: theme.previewHandle; border.color: theme.previewHandleBorder
                        }
                    }
                }
                MouseArea {
                    id: textMouse
                    objectName: "previewTextMouse"
                    anchors.fill: parent
                    hoverEnabled: true
                    preventStealing: true
                    cursorShape: textEditor.gesture ? (textEditor.corner >= 0 ? Qt.SizeFDiagCursor : Qt.ClosedHandCursor)
                        : textEditor.handleAt(mouseX, mouseY) >= 0 ? Qt.SizeFDiagCursor
                        : textEditor.hitAt(mouseX, mouseY) ? Qt.OpenHandCursor : Qt.ArrowCursor
                    onPressed: function(mouse) {
                        const corner = textEditor.handleAt(mouse.x, mouse.y);
                        const hit = corner >= 0 ? textEditor.selected : textEditor.hitAt(mouse.x, mouse.y);
                        if (!hit || !projectVm.beginTextTransform(hit.id)) { mouse.accepted = false; return; }
                        forceActiveFocus();
                        textEditor.gesture = hit;
                        textEditor.corner = corner;
                        textEditor.pressX = mouse.x; textEditor.pressY = mouse.y;
                        updateTimer.start();
                    }
                    onPositionChanged: function(mouse) {
                        const g = textEditor.gesture;
                        if (!pressed || !g) return;
                        const dx = mouse.x - textEditor.pressX, dy = mouse.y - textEditor.pressY;
                        textEditor.pendingX = g.positionX;
                        textEditor.pendingY = g.positionY;
                        textEditor.pendingScale = g.scale;
                        if (textEditor.corner < 0) {
                            textEditor.pendingX += dx / g.pixelsPerX;
                            textEditor.pendingY += dy / g.pixelsPerY;
                        } else {
                            const sx = textEditor.corner % 2 ? 1 : -1;
                            const sy = textEditor.corner >= 2 ? 1 : -1;
                            const vx = sx * g.width / 2, vy = sy * g.height / 2;
                            const ratio = 1 + (dx * vx + dy * vy) / Math.max(1, vx * vx + vy * vy);
                            textEditor.pendingScale = Math.max(0.05, Math.min(10, g.scale * ratio));
                        }
                        textEditor.pending = true;
                    }
                    onReleased: textEditor.finish(false)
                    onCanceled: textEditor.finish(true)
                    Keys.onEscapePressed: textEditor.finish(true)
                    Accessible.name: "Mover texto na prévia; arraste os cantos para redimensionar"
                }
                Component.onDestruction: finish(true)
            }
            Column {
                objectName: "previewEmptyState"
                anchors.centerIn: parent
                width: Math.max(0, parent.width - 48)
                spacing: 8
                visible: projectVm.totalDurationSeconds <= 0
                Text {
                    width: parent.width
                    text: "Pronto para criar"
                    font.family: theme.fontFamily
                    font.pixelSize: 16
                    font.weight: Font.DemiBold
                    color: theme.previewForeground
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                }
                Text {
                    width: parent.width
                    text: "Adicione um clipe à timeline para ver a prévia"
                    font.family: theme.fontFamily
                    font.pixelSize: theme.bodySize
                    color: theme.previewMuted
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                }
            }
            Rectangle {
                id: preparationOverlay
                objectName: "previewBufferingOverlay"
                visible: false
                Timer {
                    id: preparationDelay
                    interval: 200
                    property bool buffering: projectVm.playbackBuffering
                    onBufferingChanged: {
                        if(buffering) restart();
                        else { stop(); preparationOverlay.visible = false; }
                    }
                    onTriggered: preparationOverlay.visible = buffering
                }
                anchors.centerIn: parent
                width: Math.min(parent.width-24,280); height: 56; radius: 8
                color: theme.previewOverlay; border.color: theme.previewOverlayBorder
                Text {
                    anchors.centerIn: parent
                    text: "Preparando prévia · " + Math.round(projectVm.playbackBufferProgress*100) + "%"
                    color: theme.previewForeground; font.family: theme.fontFamily; font.pixelSize: theme.bodySize
                }
            }

        
            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
        }
        ColumnLayout {
            objectName: "playerTransport"
            Layout.fillWidth: true
            Layout.margins: 8
            spacing: 4
            Controls.DesignSlider {
                objectName: "previewScrubCompact"
                visible: root.compactTransport
                Layout.fillWidth: true
                from: 0; to: visible ? Math.max(1, projectVm.totalDurationSeconds, projectVm.currentPositionSeconds) : 1
                value: visible ? projectVm.currentPositionSeconds : 0
                Accessible.name: "Posição da reprodução"
                onMoved: projectVm.seek(value)
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 4
                Controls.DesignButton { visible: root.width >= 800; objectName: "previewFirstButton"; iconName: "first"; tooltip: "Ir ao início"; onClicked: projectVm.seek(0) }
                Controls.DesignButton { objectName: "previewPreviousButton"; iconName: "previous"; tooltip: "Quadro anterior"; onClicked: projectVm.stepFrame(-1) }
                Controls.DesignButton { objectName: "previewPlayButton"; primary: true; implicitWidth: 32; iconName: projectVm.isPlaying ? "pause" : "play"; tooltip: projectVm.playbackBuffering ? "Cancelar preparação" : projectVm.isPlaying ? "Pausar" : "Reproduzir"; onClicked: projectVm.togglePlay() }
                Controls.DesignButton { objectName: "previewNextButton"; iconName: "next"; tooltip: "Próximo quadro"; onClicked: projectVm.stepFrame(1) }
                Controls.DesignButton { visible: root.width >= 800; objectName: "previewLastButton"; iconName: "last"; tooltip: "Ir ao fim"; onClicked: projectVm.seek(Math.max(0, projectVm.totalDurationSeconds - 1.0 / Math.max(1, projectVm.projectFps))) }
                TimelineToolbar {
                    timelinePanel: root.timelineController
                    playerWidth: root.width
                    Layout.fillWidth: true
                    Layout.minimumWidth: root.width >= 680 ? 330 : 148
                }
                Controls.DesignSlider {
                    objectName: "previewScrubWide"
                    visible: !root.compactTransport
                    Layout.fillWidth: true; Layout.minimumWidth: 48
                    Layout.maximumWidth: 200
                    from: 0; to: visible ? Math.max(1, projectVm.totalDurationSeconds, projectVm.currentPositionSeconds) : 1
                    value: visible ? projectVm.currentPositionSeconds : 0
                    Accessible.name: "Posição da reprodução"
                    onMoved: projectVm.seek(value)
                }
                Item { visible: root.compactTransport; Layout.fillWidth: true }
                Text {
                    objectName: "previewTimecode"
                    Layout.minimumWidth: 126
                    horizontalAlignment: Text.AlignRight
                    text: projectVm.currentTimecode + " / " + projectVm.totalTimecode
                    color: theme.textPrimary
                    font.family: theme.monoFamily; font.pixelSize: 11
                
                    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                }
                Controls.DesignButton {
                    visible: root.width >= 900
                    objectName: "previewMuteButton"
                    iconName: projectVm.isMuted ? "muted" : "volume"
                    tooltip: projectVm.isMuted ? "Ativar áudio" : "Silenciar áudio"
                    onClicked: projectVm.isMuted = !projectVm.isMuted
                }
                Controls.DesignSlider {
                    objectName: "previewVolumeWide"
                    visible: root.width >= 1000
                    Layout.preferredWidth: 80
                    from: 0; to: 1; value: projectVm.previewVolume
                    Accessible.name: "Volume da prévia"
                    onMoved: projectVm.previewVolume = value
                }
                Controls.DesignButton { id: previewMoreButton; objectName: "previewMoreButton"; iconName: "more"; tooltip: "Mais controles de reprodução"; onClicked: playerMenu.popup(previewMoreButton, 0, previewMoreButton.height) }
            }
        }
    }
    Menu {
        id: playerMenu
        objectName: "previewControlsMenu"
        width: 300
        background: Rectangle { color: theme.panelBackground; border.color: theme.border; radius: 6 
            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
            Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
        }
        Controls.DesignTrackMenuItem { objectName: "previewFirstAction"; text: "Ir ao início"; onTriggered: projectVm.seek(0) }
        Controls.DesignTrackMenuItem { objectName: "previewLastAction"; text: "Ir ao fim"; onTriggered: projectVm.seek(Math.max(0, projectVm.totalDurationSeconds - 1.0 / Math.max(1, projectVm.projectFps))) }
        Controls.DesignTrackMenuItem { objectName: "previewMuteAction"; text: projectVm.isMuted ? "Ativar áudio" : "Silenciar áudio"; onTriggered: projectVm.isMuted = !projectVm.isMuted }
        Controls.DesignTrackMenuItem { objectName: "previewVolumeAction"; text: "Ajustar volume"; onTriggered: volumePopup.open() }
        Controls.DesignTrackMenuItem {
            objectName: "previewGpuAction"; text: "Aceleração da prévia"
            checkable: true; checked: projectVm.gpuPreviewEnabled; enabled: gpuPreview.nativeReady
            onTriggered: { projectVm.gpuPreviewEnabled = checked; checked = Qt.binding(() => projectVm.gpuPreviewEnabled) }
        }
        Controls.DesignTrackMenuItem {
            objectName: "previewFluencyAction"; text: "Priorizar fluidez"
            checkable: true; checked: projectVm.prioritizePreviewFluency
            onTriggered: { projectVm.prioritizePreviewFluency = checked; checked = Qt.binding(() => projectVm.prioritizePreviewFluency) }
        }
        Controls.DesignTrackMenuItem { objectName: "previewPrepareMediaAction"; text: "Preparar mídia para edição"; onTriggered: projectVm.preparePreviewMedia() }
        Controls.DesignTrackMenuItem { objectName: "previewClearDiskCacheAction"; text: "Limpar cache em disco"; onTriggered: projectVm.clearDerivedCache() }
        Controls.DesignTrackMenuItem { objectName: "previewPrepareRamAction"; text: projectVm.selectedClipId !== "" ? "Preparar clipe em RAM" : "Preparar próximos 5 s em RAM"; enabled: projectVm.totalDurationSeconds > 0; onTriggered: projectVm.prepareSelectedPreview(false) }
        Controls.DesignTrackMenuItem { objectName: "previewPrepareDiskAction"; text: projectVm.selectedClipId !== "" ? "Preparar clipe em disco" : "Preparar próximos 5 s em disco"; enabled: projectVm.totalDurationSeconds > 0; onTriggered: projectVm.prepareSelectedPreview(true) }
        Controls.DesignTrackMenuItem { objectName: "previewCancelPreparationAction"; text: "Cancelar preparação"; enabled: projectVm.previewPreparationRunning; onTriggered: projectVm.cancelPreviewPreparation() }
        delegate: Controls.DesignTrackMenuItem {
            implicitHeight: 34
            contentItem: Text { text: parent.text; color: theme.textPrimary; font.family: theme.fontFamily; font.pixelSize: 11; verticalAlignment: Text.AlignVCenter; leftPadding: 12 
                Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
            }
            background: Rectangle { color: parent.highlighted ? theme.surfaceHover : "transparent" 
                Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
            }
        }
    
        popupType: Popup.Item
        enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: theme.popupDuration; easing.type: Easing.OutCubic } }
        exit: Transition { NumberAnimation { property: "opacity"; from: 1; to: 0; duration: theme.popupDuration; easing.type: Easing.InCubic } }
    }
    Popup {
        id: volumePopup
        objectName: "previewVolumePopup"
        anchors.centerIn: parent
        width: 240; height: 104; padding: 16; modal: true
        background: Rectangle { color: theme.panelBackground; border.color: theme.controlBorder; radius: 8 
            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
            Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
        }
        ColumnLayout {
            anchors.fill: parent
            Text { text: "Volume da prévia"; color: theme.textPrimary; font.family: theme.fontFamily; font.pixelSize: 11 
                Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
            }
            Controls.DesignSlider { objectName: "previewVolumeSlider"; Layout.fillWidth: true; from: 0; to: 1; value: projectVm.previewVolume; Accessible.name: "Volume da prévia"; onMoved: projectVm.previewVolume = value }
        }
    
        enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: theme.popupDuration; easing.type: Easing.OutCubic } }
        exit: Transition { NumberAnimation { property: "opacity"; from: 1; to: 0; duration: theme.popupDuration; easing.type: Easing.InCubic } }
    }

    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
}
