// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Shapes
import ".." as Ui
import "../controls" as Controls

Rectangle {
    id: root
    readonly property QtObject theme: Ui.Theme
    color: theme.panelBackground
    border.color: theme.border
    border.width: 1

    property real pixelsPerSecond: 40.0
    function updateClipViewport() {
        const f = timelineScroll.contentItem;
        const x = f ? f.contentX : 0;
        projectVm.setTimelineViewport(Math.max(0, x / Math.max(1, pixelsPerSecond)),
            Math.max(0, (x + timelineScroll.width) / Math.max(1, pixelsPerSecond)));
    }
    onPixelsPerSecondChanged: Qt.callLater(updateClipViewport)
    onWidthChanged: Qt.callLater(updateClipViewport)
    Component.onCompleted: Qt.callLater(updateClipViewport)

    property bool trimActive: false
    property bool trimWasPlaying: false

    function beginTrim() {
        if (trimActive) return;
        trimActive = true;
        trimWasPlaying = projectVm.isPlaying;
        if (trimWasPlaying) projectVm.pause();
    }
    function endTrim() {
        const resume = trimWasPlaying;
        trimActive = false;
        trimWasPlaying = false;
        if (resume) projectVm.play();
    }
    property bool clipGestureActive: false
    property string fadeClipId: ""
    property string fadeLinkId: ""
    property bool fadeIsIn: true
    property real fadeSeconds: 0
    function selectKeepingViewport(id) {
        const f = timelineScroll.contentItem;
        const x = f ? f.contentX : 0;
        const y = f ? f.contentY : 0;
        if (projectVm.selectedClipId !== id) projectVm.selectClip(id);
        if (f) { f.contentX = x; f.contentY = y; }
        Qt.callLater(function() {
            if (f) { f.contentX = x; f.contentY = y; }
        });
    }
    Timer {
        id: fadePreviewTimer
        interval: 33
        repeat: false
        onTriggered: projectVm.previewFadeEdit(root.fadeSeconds)
    }
    function finishFade(cancel) {
        fadePreviewTimer.stop();
        if (!cancel) projectVm.previewFadeEdit(root.fadeSeconds);
        root.fadeClipId = "";
        root.fadeLinkId = "";
        projectVm.finishFadeEdit(cancel);
    }
    property real headerWidth: 128

    property string activeTool: "select"
    property bool snapEnabled: true
    property real activeSnapTime: -1

    property bool emptyPillVisible: false
    property real emptyPillX: 0
    property real emptyPillY: 0
    property real emptyPillTime: 0.0
    property int emptyPillTrack: -1
    function showEmptyCanvasPill(sec, rootX, rootY, trackIndex) {
        root.emptyPillTime = Math.max(0.0, sec);
        root.emptyPillTrack = trackIndex === undefined ? -1 : trackIndex;
        root.emptyPillX = rootX;
        root.emptyPillY = rootY;
        root.emptyPillVisible = true;
    }
    function hideEmptyCanvasPill() {
        root.emptyPillVisible = false;
    }
    function insertTextClipAtPill() {
        projectVm.addTextClipAtTime("SEU TÍTULO AQUI", 3.0, root.emptyPillTime, root.emptyPillTrack);
        root.hideEmptyCanvasPill();
    }

    property real userMaxScrolledSeconds: 0.0
    property real scrollContentX: 0
    readonly property real waveformWindowLeft: Math.max(0, Math.floor((root.scrollContentX - 128) / 128) * 128)
    readonly property real waveformWindowRight: Math.max(0, Math.ceil((root.scrollContentX + Math.max(0, timelineScroll.width - root.headerWidth) + 256) / 128) * 128)

     
     
     
     
    property bool scrubActive: false
    property string scrubSource: ""
    property int edgeDir: 0
    property real edgeMargin: 28
    property real lastEdgeViewportX: -1
    property real edgeEnterMs: 0
    property real phBaseGlobalX: 0
    property real phBaseSec: 0

     
     
     
    property string mirrorLink: ""
    property string mirrorId: ""
    property real mirrorDragPx: 0
    property real mirrorTrimLPx: 0
    property real mirrorTrimRPx: 0

    function publishMirror(clipId, linkId, dragPx, trimLPx, trimRPx) {
        root.mirrorId = clipId;
        root.mirrorLink = (linkId === undefined || linkId === null) ? "" : linkId;
        root.mirrorDragPx = dragPx;
        root.mirrorTrimLPx = trimLPx;
        root.mirrorTrimRPx = trimRPx;
    }

    function clearMirror() {
        root.mirrorLink = "";
        root.mirrorId = "";
        root.mirrorDragPx = 0;
        root.mirrorTrimLPx = 0;
        root.mirrorTrimRPx = 0;
    }

    Timer {
        id: edgeScrollTimer
        interval: 16
        repeat: true
        running: root.scrubActive && root.edgeDir !== 0
        onTriggered: root.advanceEdgeScroll()
    }

    function flickableContentX() {
        let f = timelineScroll.contentItem;
        return f ? f.contentX : 0;
    }

    function updateEdgeScroll(viewportX) {
        root.lastEdgeViewportX = viewportX;
        let w = timelineScroll.width;
        let newDir = 0;
        if (viewportX >= w - root.edgeMargin) {
            newDir = 1;
        } else if (viewportX <= root.headerWidth + root.edgeMargin) {
            newDir = (root.flickableContentX() > 1) ? -1 : 0;
        }
         
         
        if (newDir !== 0 && newDir !== root.edgeDir) {
            root.edgeEnterMs = Date.now();
        }
        root.edgeDir = newDir;
    }

    function advanceEdgeScroll() {
        if (!root.scrubActive || root.edgeDir === 0) return;
        let heldMs = Date.now() - root.edgeEnterMs;
        if (heldMs < 200) return;
        let f = timelineScroll.contentItem;
        if (!f) return;
        let w = timelineScroll.width;
        let prox;
        if (root.edgeDir > 0) {
            prox = Math.min(1, Math.max(0, (root.lastEdgeViewportX - (w - root.edgeMargin)) / root.edgeMargin));
        } else {
            prox = Math.min(1, Math.max(0, ((root.headerWidth + root.edgeMargin) - root.lastEdgeViewportX) / root.edgeMargin));
        }
         
         
        let ramp = Math.min(1, heldMs / 2000);
        let speedSecPerSec = (0.5 + 1.5 * prox) * (1 + 3 * ramp);
        let sec = Math.max(0, projectVm.currentPositionSeconds + root.edgeDir * speedSecPerSec * 0.016);
        root.ensureTimelineCapacity(sec + 5);
        let targetContentX;
        if (root.edgeDir > 0) {
            targetContentX = root.headerWidth + sec * root.pixelsPerSecond - (w - root.edgeMargin);
        } else {
            targetContentX = root.headerWidth + sec * root.pixelsPerSecond - (root.headerWidth + root.edgeMargin);
        }
        let maxX = Math.max(0, timelineCanvas.width - w);
        f.contentX = Math.max(0, Math.min(maxX, targetContentX));
        projectVm.seek(sec);
        root.activeSnapTime = -1;
        if (root.scrubSource === "playhead") {
            root.phBaseSec = sec;
        }
    }

    function stopScrub() {
        root.scrubActive = false;
        root.scrubSource = "";
        root.edgeDir = 0;
        root.activeSnapTime = -1;
    }

    function ensureTimelineCapacity(targetSeconds) {
        if (targetSeconds > userMaxScrolledSeconds) {
            userMaxScrolledSeconds = targetSeconds;
        }
    }

    function followPlayhead() {
        if (root.scrubActive || root.trimActive || root.clipGestureActive || root.fadeClipId !== "") return;
        let f = timelineScroll.contentItem;
        if (!f) return;
        const w = timelineScroll.width;
        const x = root.headerWidth + projectVm.currentPositionSeconds * root.pixelsPerSecond;
        const left = f.contentX + root.headerWidth;
        const right = f.contentX + w - 40;
        if (x >= left + 10 && x <= right) return;
        const target = x - root.headerWidth - (w - root.headerWidth) * 0.2;
        const maxX = Math.max(0, timelineCanvas.width - w);
        const clamped = Math.max(0, Math.min(maxX, target));
        if (Math.abs(f.contentX - clamped) > 0.5) f.contentX = clamped;
    }

    Connections {
        target: projectVm
        function onPositionChanged() {
            const pos = projectVm.currentPositionSeconds;
            if (pos > root.userMaxScrolledSeconds && pos > projectVm.totalDurationSeconds) {
                root.userMaxScrolledSeconds = pos;
            }
            root.followPlayhead();
        }
        function onTimelineChanged() { root.hideEmptyCanvasPill(); }
        function onSelectionChanged() { Qt.callLater(root.updateClipViewport); }
    }

    readonly property real trackRowTop: 28
    readonly property real trackRowPitch: 60
    function clipTargetRow(canvasY, clipType, currentRow) {
        const tracks = projectVm.trackSummaries;
        if (!tracks || tracks.length === 0) return currentRow;
        const want = clipType === "audio" ? "audio" : "video";
        const raw = Math.max(0, Math.min(tracks.length - 1,
            Math.floor((canvasY - root.trackRowTop) / root.trackRowPitch)));
        let best = currentRow;
        let bestDistance = 1e9;
        for (let i = 0; i < tracks.length; ++i) {
            if (tracks[i].type !== want || (tracks[i].locked && i !== currentRow)) continue;
            const distance = Math.abs(i - raw);
            if (distance < bestDistance) { bestDistance = distance; best = i; }
        }
        return best;
    }

    function snapClipMove(candidateStartSec, durationSec, clipId) {
        if (!snapEnabled) {
            root.activeSnapTime = -1;
            return candidateStartSec;
        }
        let res = projectVm.snapClipMove(candidateStartSec, durationSec, clipId, root.pixelsPerSecond);
        root.activeSnapTime = res.snapLine;
        return res.snappedTime;
    }

    function snapTrimLeft(candidateStartSec, originalEndSec, clipId) {
        if (!snapEnabled) {
            root.activeSnapTime = -1;
            return candidateStartSec;
        }
        let res = projectVm.snapTrimLeft(candidateStartSec, originalEndSec, clipId, root.pixelsPerSecond);
        root.activeSnapTime = res.snapLine;
        return res.snappedTime;
    }

    function snapTrimRight(candidateEndSec, originalStartSec, clipId) {
        if (!snapEnabled) {
            root.activeSnapTime = -1;
            return candidateEndSec;
        }
        let res = projectVm.snapTrimRight(candidateEndSec, originalStartSec, clipId, root.pixelsPerSecond);
        root.activeSnapTime = res.snapLine;
        return res.snappedTime;
    }

    function snapPlayhead(candidateSec) {
        if (!snapEnabled) {
            root.activeSnapTime = -1;
            return candidateSec;
        }
        let res = projectVm.snapPlayhead(candidateSec, root.pixelsPerSecond);
        root.activeSnapTime = res.snapLine;
        return res.snappedTime;
    }

    property real visibleTimelineSeconds: Math.max(10.0,
        (timelineScroll.width - root.headerWidth) / Math.max(1.0, root.pixelsPerSecond))
    property real activeTimelineDuration: Math.max(
        userMaxScrolledSeconds,
        projectVm.totalDurationSeconds
    ) + visibleTimelineSeconds

    property int rulerStepSeconds: root.getRulerStep(root.pixelsPerSecond)
    property real rulerStepPixels: rulerStepSeconds * root.pixelsPerSecond
    property real rulerVisibleStartX: Math.max(0, root.scrollContentX - root.headerWidth)
    property int firstRulerTickIndex: Math.max(0, Math.floor(rulerVisibleStartX / Math.max(1, root.rulerStepPixels)))
    property int visibleRulerTickCount: Math.ceil((timelineScroll ? timelineScroll.width : 1200) / Math.max(20, root.rulerStepPixels)) + 4

    function getRulerStep(pps) {
        if (pps >= 80) return 1;
        if (pps >= 35) return 2;
        if (pps >= 15) return 5;
        if (pps >= 8)  return 10;
        if (pps >= 4)  return 20;
        if (pps >= 2)  return 30;
        if (pps >= 1)  return 60;
        if (pps >= 0.5) return 120;
        if (pps >= 0.2) return 300;
        return 600;
    }

    function formatRulerTime(sec) {
        if (sec < 60) return sec + "s";
        let h = Math.floor(sec / 3600);
        let m = Math.floor((sec % 3600) / 60);
        let s = sec % 60;
        if (h > 0) {
            return h + ":" + (m < 10 ? "0" : "") + m + ":" + (s < 10 ? "0" : "") + s;
        }
        return m + ":" + (s < 10 ? "0" : "") + s;
    }

    function formatTrackName(name, type, index) {
        if (!name || name.trim() === "") {
            return (type === "video" ? "Vídeo " : "Áudio ") + (index + 1);
        }
        if (name === "V1" || name === "V 1") return "Vídeo 1";
        if (name === "A1" || name === "A 1") return "Áudio 1";
        if (/^V\d+$/i.test(name)) return "Vídeo " + name.substring(1);
        if (/^A\d+$/i.test(name)) return "Áudio " + name.substring(1);
        return name;
    }

    function applyZoomAtCursor(newZoom) {
        root.hideEmptyCanvasPill();
        let oldZoom = root.pixelsPerSecond;
        let clamped = Math.max(1.0, Math.min(150.0, newZoom));
        if (Math.abs(clamped - oldZoom) < 0.001) return;

        let cursorTime = projectVm.currentPositionSeconds;
        let flickable = timelineScroll.contentItem;

        let cursorScreenX = 0;
        let isVisible = false;
        if (flickable) {
            let cursorCanvasX = root.headerWidth + cursorTime * oldZoom;
            cursorScreenX = cursorCanvasX - flickable.contentX;
            isVisible = (cursorScreenX >= root.headerWidth && cursorScreenX <= timelineScroll.width);
        }

        root.ensureTimelineCapacity(cursorTime);
        root.pixelsPerSecond = clamped;

        if (flickable) {
            let newCursorCanvasX = root.headerWidth + cursorTime * clamped;
            let targetContentX = isVisible
                ? (newCursorCanvasX - cursorScreenX)
                : (newCursorCanvasX - (root.headerWidth + (timelineScroll.width - root.headerWidth) / 2));
            let newCanvasWidth = Math.max(timelineScroll.width, root.headerWidth + root.activeTimelineDuration * clamped);
            let maxContentX = Math.max(0, newCanvasWidth - flickable.width);
            flickable.contentX = Math.max(0, Math.min(maxContentX, targetContentX));
        }
    }

    function fitTimelineToContent() {
        root.hideEmptyCanvasPill();
        const endSeconds = Math.max(
            projectVm.totalDurationSeconds,
            projectVm.currentPositionSeconds,
            1.0
        );
        const availableWidth = Math.max(1, timelineScroll.width - root.headerWidth - 28);
        const fitZoom = Math.max(1.0,
                                 Math.min(150.0, availableWidth / endSeconds));
        root.pixelsPerSecond = fitZoom;
        const flickable = timelineScroll.contentItem;
        if (flickable) flickable.contentX = 0;
    }

    function handleTimelineWheel(event) {
        root.hideEmptyCanvasPill();
        let deltaY = (event.angleDelta ? event.angleDelta.y : 0);
        let deltaX = (event.angleDelta ? event.angleDelta.x : 0);
        let isShift = (event.modifiers !== undefined && (event.modifiers & Qt.ShiftModifier));
        let flickable = timelineScroll.contentItem;

        if (isShift || Math.abs(deltaX) > Math.abs(deltaY)) {
            let scrollDelta = isShift ? (deltaY !== 0 ? deltaY : deltaX) : deltaX;
            if (scrollDelta !== 0 && flickable) {
                event.accepted = true;
                let step = scrollDelta * 1.5;
                let targetX = Math.max(0, flickable.contentX - step);
                let visibleEndSec = (targetX + timelineScroll.width - root.headerWidth) / Math.max(1.0, root.pixelsPerSecond);
                root.ensureTimelineCapacity(visibleEndSec);
                flickable.contentX = targetX;
                return;
            }
        }

        if (deltaY === 0) return;
        event.accepted = true;

        let oldZoom = root.pixelsPerSecond;
        let factor = deltaY > 0 ? 1.15 : 0.87;
        let newZoom = Math.max(1.0, Math.min(150.0, oldZoom * factor));
        root.applyZoomAtCursor(newZoom);
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        ScrollView {
            id: timelineScroll
            objectName: "timelineScroll"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            ScrollBar.vertical: ScrollBar {
                policy: ScrollBar.AsNeeded
            }

            Connections {
                target: timelineScroll.contentItem
                function onContentXChanged() {
                    if (!timelineScroll.contentItem) return;
                    let flickable = timelineScroll.contentItem;
                    if (Math.abs(root.scrollContentX - flickable.contentX) > 0.25) {
                        root.scrollContentX = flickable.contentX;
                    }
                    let visibleSec = (flickable.contentX + timelineScroll.width - root.headerWidth) / Math.max(1.0, root.pixelsPerSecond);
                    root.ensureTimelineCapacity(visibleSec);
                    Qt.callLater(root.updateClipViewport);
                }
            }

            WheelHandler {
                id: timelineWheelHandler
                target: null
                acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                onWheel: (event) => root.handleTimelineWheel(event)
            }

            Item {
                id: timelineCanvas
                objectName: "timelineCanvas"
                width: Math.max(timelineScroll.width, root.headerWidth + root.activeTimelineDuration * root.pixelsPerSecond)
                height: Math.max(timelineScroll.height, 30 + projectVm.trackCount * root.trackRowPitch)

                MouseArea {
                    id: headersContextArea
                    objectName: "trackHeadersContextArea"
                    x: root.scrollContentX
                    width: root.headerWidth
                    height: timelineCanvas.height
                    z: 100
                    acceptedButtons: Qt.RightButton
                    onClicked: (mouse) => {
                        const row = Math.floor((mouse.y - 28) / 60)
                        trackHeadersMenu.trackIndex = mouse.y >= 28 && row >= 0 && row < projectVm.trackCount
                            ? row : -1
                        trackHeadersMenu.popup(headersContextArea, mouse.x, mouse.y)
                    }
                    onWheel: (wheel) => root.handleTimelineWheel(wheel)
                }

                Menu {
                    id: trackHeadersMenu
                    objectName: "trackHeadersContextMenu"
                    property int trackIndex: -1
                    width: 252
                    padding: 6
                    spacing: 2
                    background: Rectangle {
                        radius: 8
                        color: theme.panelBackground
                        border.color: theme.borderStrong
                    
                        Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                        Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                    }
                    Controls.DesignTrackMenuItem {
                        objectName: "createVideoLayerAction"
                        text: "Criar camada de v\u00eddeo"
                        iconName: "video"
                        onTriggered: projectVm.addVideoTrack()
                    }
                    Controls.DesignTrackMenuItem {
                        objectName: "createAudioLayerAction"
                        text: "Criar camada de \u00e1udio"
                        iconName: "audio"
                        onTriggered: projectVm.addAudioTrack()
                    }
                    MenuSeparator { visible: trackHeadersMenu.trackIndex >= 0; height: visible ? 9 : 0 }
                    Controls.DesignTrackMenuItem {
                        visible: trackHeadersMenu.trackIndex >= 0
                        height: visible ? implicitHeight : 0
                        text: "Alternar silenciamento"
                        iconName: "volume"
                        onTriggered: projectVm.toggleTrackMute(trackHeadersMenu.trackIndex)
                    }
                    Controls.DesignTrackMenuItem {
                        visible: trackHeadersMenu.trackIndex >= 0
                        height: visible ? implicitHeight : 0
                        text: "Alternar bloqueio"
                        iconName: "lock"
                        onTriggered: projectVm.toggleTrackLock(trackHeadersMenu.trackIndex)
                    }
                    Controls.DesignTrackMenuItem {
                        visible: trackHeadersMenu.trackIndex >= 0
                        height: visible ? implicitHeight : 0
                        text: "Remover camada"
                        iconName: "delete"
                        onTriggered: projectVm.removeTrack(trackHeadersMenu.trackIndex)
                    }
                
                    popupType: Popup.Item
                    enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: theme.popupDuration; easing.type: Easing.OutCubic } }
                    exit: Transition { NumberAnimation { property: "opacity"; from: 1; to: 0; duration: theme.popupDuration; easing.type: Easing.InCubic } }
                }

                Menu {
                    id: sharedClipMenu
                    objectName: "clipContextMenu"
                    width: 260
                    property var targetClip: null
                    property real clickSec: 0
                    function openForClip(clipData, sec, anchorItem, mx, my) {
                        targetClip = clipData;
                        clickSec = sec;
                        popup(anchorItem, mx, my);
                    }
                    background: Rectangle {
                        color: theme.panelHeader
                        border.color: theme.border
                        border.width: 1
                        radius: 4

                        Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                        Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                    }
                    Controls.DesignTrackMenuItem {
                        text: "Dividir no playhead (S)"
                        onTriggered: projectVm.splitAtPlayhead()
                    }
                    Controls.DesignTrackMenuItem {
                        text: "Dividir no ponto do clique"
                        onTriggered: if (sharedClipMenu.targetClip) projectVm.splitClipAtTime(sharedClipMenu.targetClip.id, sharedClipMenu.clickSec)
                    }
                    Controls.DesignTrackMenuItem {
                        text: "Colar no playhead (Ctrl+V)"
                        onTriggered: projectVm.pasteClipAtPlayhead()
                    }
                    MenuSeparator { }
                    Controls.DesignTrackMenuItem {
                        objectName: "clipGoStartAction"
                        text: "Ir para o início do clipe"
                        onTriggered: if (sharedClipMenu.targetClip) projectVm.seek(sharedClipMenu.targetClip.startSeconds)
                    }
                    Controls.DesignTrackMenuItem {
                        text: "Ir para o fim do clipe"
                        onTriggered: if (sharedClipMenu.targetClip) projectVm.seek(sharedClipMenu.targetClip.endSeconds)
                    }
                    Controls.DesignTrackMenuItem {
                        objectName: "clipRemoveFadesAction"
                        text: "Remover fade in e fade out"
                        enabled: sharedClipMenu.targetClip !== null && (sharedClipMenu.targetClip.fadeInSeconds > 0 || sharedClipMenu.targetClip.fadeOutSeconds > 0)
                        onTriggered: {
                            if (!sharedClipMenu.targetClip) return;
                            const vm = projectVm;
                            const clipId = sharedClipMenu.targetClip.id;
                            vm.setClipFadeIn(clipId, 0);
                            vm.setClipFadeOut(clipId, 0);
                        }
                    }
                    MenuSeparator { }
                    Controls.DesignTrackMenuItem {
                        text: "Duplicar (Ctrl+D)"
                        onTriggered: projectVm.duplicateSelectedClip()
                    }
                    Controls.DesignTrackMenuItem {
                        text: "Copiar (Ctrl+C)"
                        onTriggered: projectVm.copySelectedClip()
                    }
                    Controls.DesignTrackMenuItem {
                        text: "Excluir (Delete)"
                        onTriggered: projectVm.deleteSelectedClip()
                    }
                    Controls.DesignTrackMenuItem {
                        text: "Exclusão ripple (Shift+Delete)"
                        onTriggered: projectVm.rippleDeleteSelectedClip()
                    }
                    MenuSeparator { }
                    Controls.DesignTrackMenuItem {
                        text: "Desvincular áudio/vídeo (U)"
                        enabled: sharedClipMenu.targetClip !== null && sharedClipMenu.targetClip.linkId !== undefined && sharedClipMenu.targetClip.linkId !== ""
                        onTriggered: projectVm.unlinkSelectedClip()
                    }

                    popupType: Popup.Item
                    enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: theme.popupDuration; easing.type: Easing.OutCubic } }
                    exit: Transition { NumberAnimation { property: "opacity"; from: 1; to: 0; duration: theme.popupDuration; easing.type: Easing.InCubic } }
                }

                MouseArea {
                    anchors.fill: parent
                    z: 0
                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                    cursorShape: Qt.ArrowCursor
                    onWheel: (wheel) => root.handleTimelineWheel(wheel)
                    onPressed: (mouse) => {
                        if (mouse.x < root.headerWidth) {
                            mouse.accepted = false;
                            return;
                        }
                        if (mouse.button === Qt.RightButton) {
                            if (mouse.y < 28) {
                                return;
                            }
                            const pillSec = Math.max(0.0, (mouse.x - root.headerWidth) / root.pixelsPerSecond);
                            root.ensureTimelineCapacity(pillSec);
                            const pillRoot = timelineCanvas.mapToItem(root, mouse.x, mouse.y);
                            root.showEmptyCanvasPill(pillSec, pillRoot.x, pillRoot.y);
                            return;
                        }
                        projectVm.clearSelection();
                        root.hideEmptyCanvasPill();
                        let sec = Math.max(0.0, (mouse.x - root.headerWidth) / root.pixelsPerSecond);
                        root.ensureTimelineCapacity(sec);
                        projectVm.seek(sec);
                        root.scrubActive = true;
                        root.scrubSource = "canvas";
                        root.edgeDir = 0;
                        root.updateEdgeScroll(mouse.x - root.flickableContentX());
                    }
                    onPositionChanged: (mouse) => {
                        if (pressed && (mouse.buttons & Qt.LeftButton)) {
                            root.updateEdgeScroll(mouse.x - root.flickableContentX());
                            if (root.edgeDir === 0) {
                                let sec = Math.max(0.0, (mouse.x - root.headerWidth) / root.pixelsPerSecond);
                                root.ensureTimelineCapacity(sec);
                                projectVm.seek(sec);
                            }
                        }
                    }
                    onReleased: (mouse) => {
                        root.stopScrub();
                    }
                    onCanceled: root.stopScrub()
                }

                Rectangle {
                    id: timeRuler
                    x: root.headerWidth
                    y: 0
                    width: timelineCanvas.width - root.headerWidth
                    height: 28
                    color: theme.panelBackground
                    border.color: theme.surfaceHover
                    border.width: 1
                    z: 50
                    clip: true
                    Repeater {
                        model: projectVm.preparedPreviewRanges
                        Rectangle {
                            required property var modelData
                            objectName: "preparedPreviewRange"
                            x: modelData.start * root.pixelsPerSecond
                            y: timeRuler.height - 3
                            width: Math.max(1,(modelData.end-modelData.start)*root.pixelsPerSecond)
                            height: 3; color: modelData.disk ? theme.preparedDisk : theme.preparedRam; z: 20
                        }
                    }

                    MouseArea {
                        id: rulerMouseArea
                        anchors.fill: parent
                        preventStealing: true
                        cursorShape: Qt.PointingHandCursor
                        property bool wasPlaying: false

                        onWheel: (wheel) => root.handleTimelineWheel(wheel)

                        function doSeek(mouseX) {
                            let rawSec = Math.max(0.0, mouseX / root.pixelsPerSecond);
                            let sec = root.snapPlayhead(rawSec);
                            root.ensureTimelineCapacity(sec);
                            projectVm.seek(sec);
                        }

                        onPressed: (mouse) => {
                            projectVm.clearSelection();
                            root.hideEmptyCanvasPill();
                            wasPlaying = projectVm.isPlaying;
                            if (wasPlaying) projectVm.pause();
                            root.scrubActive = true;
                            root.scrubSource = "ruler";
                            root.edgeDir = 0;
                            doSeek(mouse.x);
                            root.updateEdgeScroll(root.headerWidth + mouse.x - root.flickableContentX());
                        }

                        onPositionChanged: (mouse) => {
                            if (pressed) {
                                root.updateEdgeScroll(root.headerWidth + mouse.x - root.flickableContentX());
                                 
                                if (root.edgeDir === 0) {
                                    doSeek(mouse.x);
                                }
                            }
                        }

                        onReleased: {
                            root.stopScrub();
                            if (wasPlaying) {
                                projectVm.play();
                            }
                        }
                        onCanceled: {
                            root.stopScrub();
                            if (wasPlaying) {
                                projectVm.play();
                            }
                        }
                    }

                    Repeater {
                        model: root.visibleRulerTickCount
                        Item {
                            property int tickIndex: root.firstRulerTickIndex + index
                            x: tickIndex * root.rulerStepPixels
                            y: 0
                            width: root.rulerStepPixels
                            height: 28
                            visible: (tickIndex * root.rulerStepPixels) < timeRuler.width

                            Rectangle {
                                width: 1
                                height: 8
                                color: theme.borderStrong
                                anchors.left: parent.left
                                anchors.bottom: parent.bottom
                            
                                Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                            }

                            Rectangle {
                                visible: parent.width > 40
                                x: parent.width / 2
                                width: 1
                                height: 4
                                color: theme.border
                                anchors.bottom: parent.bottom
                            
                                Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                            }

                            Text {
                                text: root.formatRulerTime(tickIndex * root.rulerStepSeconds)
                                font.family: "Consolas"
                                font.pixelSize: 11
                                color: theme.textMuted
                                anchors.left: parent.left
                                anchors.leftMargin: 4
                                anchors.top: parent.top
                                anchors.topMargin: 4
                            
                                Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                            }
                        }
                    }
                
                    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                    Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                }

                Rectangle {
                    x: root.scrollContentX
                    y: 0
                    width: root.headerWidth
                    height: 28
                    color: theme.panelHeader
                    border.color: theme.surfaceHover
                    border.width: 1
                    z: 60

                    Text { font.family: theme.fontFamily;
                        anchors.centerIn: parent
                        text: "Trilhas"
                        font.pixelSize: 11
                        font.bold: true
                        font.letterSpacing: 0
                        color: theme.textMuted
                    
                        Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                    }
                
                    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                    Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                }

                Column {
                    x: 0
                    y: 28
                    width: timelineCanvas.width
                    spacing: 4

                    Repeater {
                        model: projectVm.timelineModel

                        Rectangle {
                            id: trackRow
                            property bool trackLocked: modelData.locked
                            property int trackIndex: modelData.index
                            property string trackType: modelData.type
                            property bool clipDragging: false
                            property real dragDy: 0
                            width: timelineCanvas.width
                            height: 56
                            color: theme.panelBackground
                            border.color: theme.controlBackground
                            border.width: 1
                            z: (dragDy !== 0 || clipDragging) ? 50 : 0
                            transform: Translate { y: trackRow.dragDy }

                            Rectangle {
                                id: trackHeader
                                x: root.scrollContentX
                                width: root.headerWidth
                                height: parent.height
                                color: theme.panelHeader
                                border.color: theme.surfaceHover
                                border.width: 1
                                z: 10

                                MouseArea {
                                    id: trackGrip
                                    anchors.fill: parent
                                    cursorShape: Qt.SizeVerCursor
                                    preventStealing: true
                                    property real startY: 0
                                    property int startIndex: -1
                                    property int targetIndex: -1

                                    Column {
                                        anchors.left: parent.left
                                        anchors.leftMargin: 6
                                        anchors.verticalCenter: parent.verticalCenter
                                        spacing: 3
                                        Repeater {
                                            model: 3
                                            Rectangle { width: 4; height: 2; radius: 1; color: theme.textMuted 
                                                Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                                            }
                                        }
                                    }

                                    onPressed: (mouse) => {
                                        startY = mapToItem(timelineCanvas, mouse.x, mouse.y).y;
                                        startIndex = modelData.index;
                                        targetIndex = startIndex;
                                    }
                                    onPositionChanged: (mouse) => {
                                        if (!pressed) return;
                                        const dy = mapToItem(timelineCanvas, mouse.x, mouse.y).y - startY;
                                        trackRow.dragDy = dy;
                                        const rows = Math.round(dy / root.trackRowPitch);
                                        targetIndex = Math.max(0, Math.min(projectVm.trackCount - 1, startIndex + rows));
                                    }
                                    onReleased: {
                                        trackRow.dragDy = 0;
                                        if (startIndex >= 0 && targetIndex !== startIndex) {
                                            projectVm.moveTrack(startIndex, targetIndex);
                                        }
                                        startIndex = -1;
                                        targetIndex = -1;
                                    }
                                    onCanceled: {
                                        trackRow.dragDy = 0;
                                        startIndex = -1;
                                        targetIndex = -1;
                                    }
                                }

                                ColumnLayout {
                                    anchors.fill: parent
                                    anchors.margins: 6
                                    anchors.leftMargin: 14
                                    spacing: 4

                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 6

                                        Rectangle {
                                            implicitWidth: 3
                                            implicitHeight: 14
                                            radius: 1.5
                                            color: modelData.type === "video" ? theme.textPrimary : theme.textMuted
                                        
                                            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                                        }

                                        Text { font.family: theme.fontFamily;
                                            text: root.formatTrackName(modelData.name, modelData.type, modelData.index)
                                            font.pixelSize: 11
                                            font.bold: true
                                            color: theme.textPrimary
                                            elide: Text.ElideRight
                                            Layout.fillWidth: true
                                        
                                            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                                        }
                                    }

                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 4

                                        Controls.DesignButton {
                                            implicitWidth: 36
                                            iconName: modelData.muted ? "muted" : "volume"
                                            objectName: "trackMute_" + modelData.index
                                            tooltip: modelData.muted ? "Ativar áudio da faixa" : "Silenciar faixa"
                                            selected: modelData.muted
                                            onClicked: projectVm.toggleTrackMute(modelData.index)
                                        }

                                        Controls.DesignButton {
                                            implicitWidth: 36
                                            iconName: modelData.locked ? "lock" : "lockOpen"
                                            objectName: "trackLock_" + modelData.index
                                            tooltip: modelData.locked ? "Desbloquear faixa" : "Bloquear faixa"
                                            selected: modelData.locked
                                            onClicked: projectVm.toggleTrackLock(modelData.index)
                                        }

                                        Item { Layout.fillWidth: true }

                                        Rectangle {
                                            width: 5
                                            height: 5
                                            radius: 2.5
                                            color: modelData.type === "video" ? theme.textPrimary : theme.textMuted
                                        
                                            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                                        }
                                    }
                                }


                            
                                Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                                Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                            }

                            Item {
                                id: clipsContainer
                                x: root.headerWidth
                                width: parent.width - root.headerWidth
                                height: parent.height

                                MouseArea {
                                    id: trackClipsArea
                                    anchors.fill: parent
                                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                                    preventStealing: true
                                    cursorShape: Qt.ArrowCursor
                                    onWheel: (wheel) => root.handleTimelineWheel(wheel)

                                    function doSeek(mouseX) {
                                        let sec = Math.max(0.0, mouseX / root.pixelsPerSecond);
                                        root.ensureTimelineCapacity(sec);
                                        projectVm.seek(sec);
                                    }

                                    onPressed: (mouse) => {
                                        if (mouse.button === Qt.RightButton) {
                                            const clipsPillCanvas = trackClipsArea.mapToItem(timelineCanvas, mouse.x, mouse.y);
                                            const clipsPillSec = Math.max(0.0, (clipsPillCanvas.x - root.headerWidth) / root.pixelsPerSecond);
                                            root.ensureTimelineCapacity(clipsPillSec);
                                            const clipsPillRoot = timelineCanvas.mapToItem(root, clipsPillCanvas.x, clipsPillCanvas.y);
                                            root.showEmptyCanvasPill(clipsPillSec, clipsPillRoot.x, clipsPillRoot.y,
                                                                         trackRow.trackType === "video" ? trackRow.trackIndex : -1);
                                            return;
                                        }
                                        projectVm.clearSelection();
                                        root.hideEmptyCanvasPill();
                                        root.scrubActive = true;
                                        root.scrubSource = "clips";
                                        root.edgeDir = 0;
                                        doSeek(mouse.x);
                                        root.updateEdgeScroll(root.headerWidth + mouse.x - root.flickableContentX());
                                    }

                                    onPositionChanged: (mouse) => {
                                        if (pressed && (mouse.buttons & Qt.LeftButton)) {
                                            root.updateEdgeScroll(root.headerWidth + mouse.x - root.flickableContentX());
                                            if (root.edgeDir === 0) {
                                                doSeek(mouse.x);
                                            }
                                        }
                                    }
                                    onReleased: root.stopScrub()
                                    onCanceled: root.stopScrub()
                                }

                                Repeater {
                                    model: modelData.clipsModel

                                    Rectangle {
                                        id: clipBlock
                                        objectName: "timelineClip_" + modelData.id
                                        property bool isSelected: modelData.id === projectVm.selectedClipId
                                                                  || modelData.id === projectVm.selectedLinkedClipId

                                        property real visualDragOffset: 0
                                        property real visualDragDy: 0
                                        property int dragRow: trackRow.trackIndex
                                        property real visualTrimLeftOffset: 0
                                        property real visualTrimRightOffset: 0
                                         
                                        property bool isMirrorTarget: modelData.linkId !== undefined && modelData.linkId !== ""
                                            && root.mirrorLink !== "" && modelData.linkId === root.mirrorLink
                                            && modelData.id !== root.mirrorId
                                        property real mirrorDragEff: isMirrorTarget ? root.mirrorDragPx : 0
                                        property real mirrorTrimLEff: isMirrorTarget ? root.mirrorTrimLPx : 0
                                        property real mirrorTrimREff: isMirrorTarget ? root.mirrorTrimRPx : 0
                                        property bool liveFadeTarget: !trackRow.trackLocked && (modelData.id === root.fadeClipId
                                            || (root.fadeLinkId !== "" && modelData.linkId === root.fadeLinkId))
                                        property real visualFadeInSec: 0
                                        property real visualFadeOutSec: 0
                                        property real visualTransitionInSec: 0
                                        property bool isMoving: false
                                        property bool isTrimmingLeft: false
                                        property bool isTrimmingRight: false
                                        property bool isAdjustingFadeIn: false
                                        property bool isAdjustingFadeOut: false
                                        property real lastEdgeMs: 0
                                        property bool edgeInZone: false
                                        property real edgeSinceMs: 0
                                         
                                         
                                        property int dragOverEdge: 0

                                         
                                         
                                        Timer {
                                            id: clipEdgeScrollTimer
                                            interval: 16
                                            repeat: true
                                            running: clipBlock.isMoving && clipBlock.dragOverEdge !== 0
                                            onTriggered: {
                                                let flickable = timelineScroll.contentItem;
                                                if (!flickable) return;
                                                let now = Date.now();
                                                if ((now - clipBlock.edgeSinceMs) < 300) return;
                                                let dt = Math.min(0.12, Math.max(0.008, (now - clipBlock.lastEdgeMs) / 1000));
                                                clipBlock.lastEdgeMs = now;
                                                let step = dt * 120;
                                                if (clipBlock.dragOverEdge > 0) {
                                                    let maxX = Math.max(0, timelineCanvas.width - timelineScroll.width);
                                                    flickable.contentX = Math.min(maxX, flickable.contentX + step);
                                                    root.ensureTimelineCapacity((flickable.contentX + timelineScroll.width) / root.pixelsPerSecond);
                                                } else if (flickable.contentX > 0) {
                                                    flickable.contentX = Math.max(0, flickable.contentX - step);
                                                }
                                            }
                                        }

                                        Binding {
                                            target: clipBlock
                                            property: "visualFadeInSec"
                                            value: clipBlock.liveFadeTarget && root.fadeIsIn ? Math.min(modelData.durationSeconds, root.fadeSeconds) : (modelData.fadeInSeconds || 0)
                                            when: !clipBlock.isAdjustingFadeIn
                                        }
                                        Binding {
                                            target: clipBlock
                                            property: "visualFadeOutSec"
                                            value: clipBlock.liveFadeTarget && !root.fadeIsIn ? Math.min(modelData.durationSeconds, root.fadeSeconds) : (modelData.fadeOutSeconds || 0)
                                            when: !clipBlock.isAdjustingFadeOut
                                        }
                                        Binding {
                                            target: clipBlock
                                            property: "visualTransitionInSec"
                                            value: modelData.transitionInSeconds || 0
                                        }

                                        x: Math.max(0, (modelData.startSeconds * root.pixelsPerSecond) + visualDragOffset + visualTrimLeftOffset + mirrorDragEff + mirrorTrimLEff)
                                        y: 5 + visualDragDy
                                        width: Math.max(20, (modelData.durationSeconds * root.pixelsPerSecond) - visualTrimLeftOffset + visualTrimRightOffset - mirrorTrimLEff + mirrorTrimREff)
                                        readonly property real visualDurationSeconds: Math.max(0, (modelData.durationSeconds * root.pixelsPerSecond) - visualTrimLeftOffset + visualTrimRightOffset - mirrorTrimLEff + mirrorTrimREff) / Math.max(0.0001, root.pixelsPerSecond)
                                        height: clipsContainer.height - 10
                                        radius: 3
                                        clip: false
                                        z: modelData.startSeconds / (1.0 + modelData.startSeconds)

                                        color: isSelected ? theme.border : (modelData.type === "text" ? theme.surfaceHover : (modelData.type === "audio" ? theme.panelBackground : theme.surfaceHover))
                                        border.color: isSelected ? theme.textPrimary : (modelData.type === "text" ? theme.borderStrong : (modelData.type === "audio" ? theme.accentSoft : theme.border))
                                        border.width: isSelected ? 2 : 1

                                        Rectangle {
                                            anchors.left: parent.left
                                            anchors.right: parent.right
                                            anchors.top: parent.top
                                            anchors.leftMargin: clipBlock.isSelected ? 1 : 0
                                            anchors.rightMargin: clipBlock.isSelected ? 1 : 0
                                            anchors.topMargin: clipBlock.isSelected ? 1 : 0
                                            height: 2
                                            color: clipBlock.isSelected ? theme.textPrimary : (modelData.type === "text" ? theme.textMuted : (modelData.type === "video" ? theme.textMuted : theme.border))
                                            z: 4
                                        
                                            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                                        }

                                        Rectangle {
                                            x: 0
                                            anchors.top: parent.top
                                            anchors.bottom: parent.bottom
                                            width: Math.min(clipBlock.width,
                                                            clipBlock.visualTransitionInSec * root.pixelsPerSecond)
                                            visible: width > 2
                                            color: theme.accent
                                            opacity: 0.28
                                            border.color: theme.accent
                                            border.width: 1
                                            z: 3
                                        
                                            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                                            Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                                        }

                                        Canvas {
                                            id: audioWaveformCanvas
                                            objectName: modelData.type === "audio" ? "audioWaveformCanvas" : ""
                                            property color paletteForeground: clipBlock.isSelected ? theme.textPrimary : theme.textSecondary
                                            onPaletteForegroundChanged: if (visible) requestPaint()
                                            readonly property real innerW: Math.max(1, clipBlock.width - 14)
                                            readonly property real visLeft: Math.max(7, root.waveformWindowLeft - clipBlock.x)
                                            readonly property real visRight: Math.min(clipBlock.width - 7, root.waveformWindowRight - clipBlock.x)
                                            readonly property real visW: Math.max(0, visRight - visLeft)
                                            readonly property var waveformPeaks: {
                                                if (modelData.type !== "audio" || clipBlock.width < 48 || visW < 2) return [];
                                                projectVm.audioWaveformRevision;
                                                const clipDuration = Math.max(0, modelData.durationSeconds || 0);
                                                const sourceIn = Math.max(0, modelData.sourceInSeconds || 0);
                                                const r0 = Math.max(0, Math.min(1, (visLeft - 7) / innerW));
                                                const r1 = Math.max(r0, Math.min(1, (visLeft - 7 + visW) / innerW));
                                                const buckets = Math.min(1200, Math.max(1, Math.floor(visW)));
                                                return projectVm.waveformSlice(modelData.assetId, sourceIn + r0 * clipDuration, sourceIn + r1 * clipDuration, buckets);
                                            }
                                            onWaveformPeaksChanged: {
                                                if (visible && waveformPeaks && waveformPeaks.length > 0)
                                                    requestPaint()
                                            }
                                            x: visLeft
                                            y: 20
                                            width: modelData.type === "audio" ? visW : 0
                                            height: modelData.type === "audio" ? Math.max(0, clipBlock.height - 27) : 0
                                            visible: modelData.type === "audio"
                                                     && clipBlock.width >= 48
                                                     && visW >= 2
                                                     && clipBlock.height >= 32
                                                     && waveformPeaks.length > 0
                                            z: 2
                                            renderTarget: Canvas.Image

                                            onPaint: {
                                                let context = getContext("2d");
                                                context.reset();
                                                context.clearRect(0, 0, width, height);

                                                const peaks = waveformPeaks;
                                                if (!peaks || peaks.length === 0 || width <= 0 || height <= 0) return;
                                                const center = height * 0.5;
                                                const maxAmplitude = Math.max(1, height * 0.46);
                                                const n = peaks.length;

                                                const cols = Math.max(1, Math.floor(width));
                                                const tops = new Array(cols);
                                                const bottoms = new Array(cols);
                                                for (let x = 0; x < cols; x += 1) {
                                                    const idx = Math.min(n - 1, Math.floor((x / cols) * n));
                                                    const peak = Number(peaks[idx]) || 0;
                                                    const amplitude = Math.max(0, Math.min(1, Math.sqrt(peak)));
                                                    const extent = Math.max(0.5, amplitude * maxAmplitude);
                                                    tops[x] = center - extent;
                                                    bottoms[x] = center + extent;
                                                }

                                                const ink = clipBlock.isSelected ? theme.textPrimary : theme.textSecondary;
                                                context.beginPath();
                                                context.moveTo(0.5, tops[0]);
                                                for (let x = 1; x < cols; x += 1) context.lineTo(x + 0.5, tops[x]);
                                                for (let x = cols - 1; x >= 0; x -= 1) context.lineTo(x + 0.5, bottoms[x]);
                                                context.closePath();
                                                context.globalAlpha = 0.35;
                                                context.fillStyle = ink;
                                                context.fill();

                                                context.beginPath();
                                                context.moveTo(0.5, tops[0]);
                                                for (let x = 1; x < cols; x += 1) context.lineTo(x + 0.5, tops[x]);
                                                context.moveTo(0.5, bottoms[0]);
                                                for (let x = 1; x < cols; x += 1) context.lineTo(x + 0.5, bottoms[x]);
                                                context.globalAlpha = 0.95;
                                                context.strokeStyle = ink;
                                                context.lineWidth = 1;
                                                context.stroke();
                                            }

                                            onVisibleChanged: if (visible) requestPaint()
                                            onWidthChanged: if (visible) requestPaint()
                                            onHeightChanged: if (visible) requestPaint()
                                        }

                                        Shape {
                                            id: fadeInShape
                                            anchors.left: parent.left
                                            anchors.top: parent.top
                                            anchors.bottom: parent.bottom
                                            width: Math.min(clipBlock.width, Math.max(0, clipBlock.visualFadeInSec * root.pixelsPerSecond))
                                            visible: width > 1
                                            z: 3
                                            opacity: clipBlock.isSelected || fadeInMouseArea.containsMouse || fadeInMouseArea.dragging ? 1 : 0.6

                                            ShapePath {
                                                strokeColor: "transparent"
                                                fillColor: Qt.rgba(0, 0, 0, theme.isLight ? 0.05 : 0.14)
                                                startX: 0
                                                startY: fadeInShape.height
                                                PathLine { x: fadeInShape.width; y: 0 }
                                                PathLine { x: 0; y: 0 }
                                                PathLine { x: 0; y: fadeInShape.height }
                                            }
                                            ShapePath {
                                                strokeColor: Qt.alpha(theme.textSecondary, 0.55)
                                                strokeWidth: 1
                                                fillColor: "transparent"
                                                startX: 1
                                                startY: fadeInShape.height - 2
                                                PathLine { x: fadeInShape.width - 1; y: 2 }
                                            }
                                        }

                                        Shape {
                                            id: fadeOutShape
                                            anchors.right: parent.right
                                            anchors.top: parent.top
                                            anchors.bottom: parent.bottom
                                            width: Math.min(clipBlock.width, Math.max(0, clipBlock.visualFadeOutSec * root.pixelsPerSecond))
                                            visible: width > 1
                                            z: 3
                                            opacity: clipBlock.isSelected || fadeOutMouseArea.containsMouse || fadeOutMouseArea.dragging ? 1 : 0.6

                                            ShapePath {
                                                strokeColor: "transparent"
                                                fillColor: Qt.rgba(0, 0, 0, theme.isLight ? 0.05 : 0.14)
                                                startX: 0
                                                startY: 0
                                                PathLine { x: fadeOutShape.width; y: fadeOutShape.height }
                                                PathLine { x: fadeOutShape.width; y: 0 }
                                                PathLine { x: 0; y: 0 }
                                            }
                                            ShapePath {
                                                strokeColor: Qt.alpha(theme.textSecondary, 0.55)
                                                strokeWidth: 1
                                                fillColor: "transparent"
                                                startX: 1
                                                startY: 2
                                                PathLine { x: fadeOutShape.width - 1; y: fadeOutShape.height - 2 }
                                            }
                                        }

                                        RowLayout {
                                            anchors.fill: parent
                                            anchors.margins: 6
                                            spacing: 6
                                            z: 6
                                            enabled: false
                                            clip: true

                                            Rectangle {
                                                visible: modelData.type === "text"
                                                implicitWidth: 26
                                                implicitHeight: 14
                                                radius: 2
                                                color: theme.textPrimary
                                                Text { font.family: theme.fontFamily;
                                                    anchors.centerIn: parent
                                                    text: "TXT"
                                                    font.pixelSize: 11
                                                    font.bold: true
                                                    color: theme.previewBackground
                                                
                                                    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                                                }
                                            
                                                Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                                            }

                                            Text { font.family: theme.fontFamily;
                                                text: modelData.name
                                                font.pixelSize: 11
                                                font.bold: true
                                                color: clipBlock.isSelected ? theme.textPrimary : (modelData.type === "audio" ? theme.textSecondary : theme.textPrimary)
                                                elide: Text.ElideRight
                                                Layout.fillWidth: true
                                            
                                                Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                                            }

                                            Rectangle {
                                                implicitWidth: clipDurText.implicitWidth + 8
                                                implicitHeight: 16
                                                radius: 2
                                                color: clipBlock.isSelected ? theme.surfaceHover : theme.panelBackground
                                                border.color: clipBlock.isSelected ? theme.borderStrong : theme.border
                                                border.width: 1

                                                Text {
                                                    id: clipDurText
                                                    anchors.centerIn: parent
                                                    text: clipBlock.visualDurationSeconds.toFixed(1) + "s"
                                                    font.family: "Consolas"
                                                    font.pixelSize: 11
                                                    color: clipBlock.isSelected ? theme.textPrimary : theme.textMuted
                                                
                                                    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                                                }
                                            
                                                Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                                                Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                                            }
                                        }

                                        Rectangle {
                                            id: razorCutGuide
                                            visible: root.activeTool === "razor" && clipMoveMouseArea.containsMouse
                                            x: clipMoveMouseArea.mouseX
                                            y: 0
                                            width: 1
                                            height: clipBlock.height
                                            color: theme.textPrimary
                                            z: 32

                                            Rectangle {
                                                anchors.horizontalCenter: parent.horizontalCenter
                                                y: -4
                                                width: 10
                                                height: 10
                                                radius: 2
                                                color: theme.textPrimary
                                                border.color: theme.previewBackground
                                                border.width: 1

                                                Rectangle {
                                                    anchors.centerIn: parent
                                                    width: 8
                                                    height: 1
                                                    rotation: 45
                                                    color: theme.panelBackground
                                                }
                                                Rectangle {
                                                    anchors.centerIn: parent
                                                    width: 8
                                                    height: 1
                                                    rotation: -45
                                                    color: theme.panelBackground
                                                }
                                            
                                                Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                                                Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                                            }
                                        
                                            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                                        }

                                        MouseArea {
                                            id: clipMoveMouseArea
                                            preventStealing: true
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            z: 5
                                            cursorShape: root.activeTool === "razor" ? Qt.CrossCursor : (clipBlock.isMoving ? Qt.ClosedHandCursor : Qt.ArrowCursor)
                                            property real pressGrabOffset: 0
                                            property real pressCanvasY: 0

                                            onWheel: (wheel) => root.handleTimelineWheel(wheel)

                                            onPressed: (mouse) => {
                                                if (trackRow.trackLocked) {
                                                    mouse.accepted = false;
                                                    return;
                                                }
                                                if (root.activeTool === "razor") {
                                                    let cutSec = modelData.startSeconds + (mouse.x / root.pixelsPerSecond);
                                                    projectVm.splitClipAtTime(modelData.id, cutSec);
                                                    return;
                                                }
                                                root.clipGestureActive = true;
                                                root.selectKeepingViewport(modelData.id);
                                                let pt = mapToItem(clipsContainer, mouse.x, mouse.y);
                                                let curStartPx = modelData.startSeconds * root.pixelsPerSecond;
                                                pressGrabOffset = pt.x - curStartPx;
                                                pressCanvasY = mapToItem(timelineCanvas, mouse.x, mouse.y).y;
                                                clipBlock.isMoving = false;
                                                clipBlock.visualDragOffset = 0;
                                                clipBlock.visualDragDy = 0;
                                                clipBlock.dragRow = trackRow.trackIndex;
                                                trackRow.clipDragging = false;
                                                clipBlock.lastEdgeMs = Date.now();
                                                clipBlock.edgeInZone = false;
                                                clipBlock.dragOverEdge = 0;
                                                root.publishMirror(modelData.id, modelData.linkId, 0, 0, 0);
                                            }

                                            onPositionChanged: (mouse) => {
                                                if (pressed && root.activeTool !== "razor") {
                                                    let pt = mapToItem(clipsContainer, mouse.x, mouse.y);
                                                    let curStartPx = modelData.startSeconds * root.pixelsPerSecond;
                                                    let targetPx = Math.max(0, pt.x - pressGrabOffset);
                                                    let candidateSec = Math.max(0.0, targetPx / root.pixelsPerSecond);
                                                    let snappedSec = root.snapClipMove(candidateSec, modelData.durationSeconds, modelData.id);
                                                    let snappedPx = snappedSec * root.pixelsPerSecond;
                                                    let offset = snappedPx - curStartPx;
                                                    let movedDist = Math.abs(pt.x - (curStartPx + pressGrabOffset));
                                                    let canvasPt = mapToItem(timelineCanvas, mouse.x, mouse.y);
                                                    let movedY = Math.abs(canvasPt.y - pressCanvasY);
                                                    if (!clipBlock.isMoving && (movedDist > 4 || movedY > 6)) {
                                                        clipBlock.isMoving = true;
                                                        trackRow.clipDragging = true;
                                                    }
                                                    if (clipBlock.isMoving) {
                                                        let row = root.clipTargetRow(canvasPt.y, modelData.type, trackRow.trackIndex);
                                                        clipBlock.dragRow = row;
                                                        clipBlock.visualDragDy = (row - trackRow.trackIndex) * root.trackRowPitch;
                                                        clipBlock.visualDragOffset = offset;
                                                        root.publishMirror(modelData.id, modelData.linkId, offset, 0, 0);

                                                         
                                                         
                                                         
                                                        let flickable = timelineScroll.contentItem;
                                                        if (flickable) {
                                                            let g = mapToGlobal(mouse.x, mouse.y);
                                                            let scrollBounds = timelineScroll.mapToGlobal(0, 0);
                                                            let localScrollX = g.x - scrollBounds.x;
                                                            let now = Date.now();
                                                            let inZone = (localScrollX > timelineScroll.width - root.edgeMargin)
                                                                || (localScrollX < root.headerWidth + root.edgeMargin && flickable.contentX > 0);
                                                            if (!inZone) {
                                                                clipBlock.edgeInZone = false;
                                                                clipBlock.dragOverEdge = 0;
                                                            } else {
                                                                if (!clipBlock.edgeInZone) {
                                                                    clipBlock.edgeInZone = true;
                                                                    clipBlock.edgeSinceMs = now;
                                                                    clipBlock.lastEdgeMs = now;
                                                                }
                                                                clipBlock.dragOverEdge = (localScrollX > timelineScroll.width - root.edgeMargin) ? 1 : -1;
                                                            }
                                                        }
                                                    }
                                                }
                                            }

                                            onReleased: {
                                                root.clipGestureActive = false;
                                                root.activeSnapTime = -1;
                                                root.clearMirror();
                                                clipBlock.dragOverEdge = 0;
                                                if (clipBlock.isMoving) {
                                                    let finalSec = Math.max(0.0, modelData.startSeconds + (clipBlock.visualDragOffset / root.pixelsPerSecond));
                                                    let targetRow = clipBlock.dragRow;
                                                    let sourceRow = trackRow.trackIndex;
                                                    clipBlock.visualDragOffset = 0;
                                                    clipBlock.visualDragDy = 0;
                                                    clipBlock.isMoving = false;
                                                    trackRow.clipDragging = false;
                                                    root.ensureTimelineCapacity(finalSec + (modelData.durationSeconds || 5.0));
                                                    if (targetRow !== sourceRow) {
                                                        projectVm.moveClipToTrack(modelData.id, finalSec, targetRow);
                                                    } else {
                                                        projectVm.moveClip(modelData.id, finalSec);
                                                    }
                                                } else {
                                                    clipBlock.visualDragOffset = 0;
                                                    clipBlock.visualDragDy = 0;
                                                    clipBlock.isMoving = false;
                                                    trackRow.clipDragging = false;
                                                }
                                            }
                                            onCanceled: {
                                                root.clipGestureActive = false;
                                                root.activeSnapTime = -1;
                                                root.clearMirror();
                                                clipBlock.dragOverEdge = 0;
                                                clipBlock.visualDragOffset = 0;
                                                clipBlock.visualDragDy = 0;
                                                clipBlock.isMoving = false;
                                                trackRow.clipDragging = false;
                                            }
                                        }

                                        MouseArea {
                                            anchors.fill: parent
                                            acceptedButtons: Qt.RightButton
                                            z: 40
                                            onClicked: (mouse) => {
                                                if (mouse.button === Qt.RightButton) {
                                                    root.selectKeepingViewport(modelData.id);
                                                    sharedClipMenu.openForClip(
                                                        modelData,
                                                        modelData.startSeconds + mouse.x / root.pixelsPerSecond,
                                                        this,
                                                        mouse.x,
                                                        mouse.y);
                                                }
                                            }
                                        }

                                        Item {
                                            id: fadeInHandleItem
                                            objectName: "fadeInHandle"
                                            property real currentFadeInSec: clipBlock.visualFadeInSec
                                            x: Math.max(0, Math.min(clipBlock.width - 14, (currentFadeInSec * root.pixelsPerSecond) - 7))
                                            y: 0
                                            width: 14
                                            height: 14
                                            z: 25
                                            visible: clipBlock.width > 24
                                            opacity: (fadeInMouseArea.containsMouse || fadeInMouseArea.dragging || clipMoveMouseArea.containsMouse || currentFadeInSec > 0) ? 1.0 : 0.0

                                            Behavior on opacity {
                                                NumberAnimation { duration: 120 }
                                            }

                                            Rectangle {
                                                anchors.horizontalCenter: parent.horizontalCenter
                                                y: 2
                                                width: fadeInMouseArea.containsMouse || fadeInMouseArea.dragging ? 8 : 6
                                                height: width
                                                radius: width / 2
                                                color: theme.textPrimary
                                                border.color: theme.panelBackground
                                                border.width: 1
                                            
                                                Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                                                Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                                            }

                                            MouseArea {
                                                id: fadeInMouseArea
                                                anchors.fill: parent
                                                anchors.margins: -4
                                                preventStealing: true
                                                cursorShape: Qt.SizeHorCursor
                                                hoverEnabled: true
                                                property bool dragging: false
                                                property real startPressContainerX: 0
                                                property real startFadeSec: 0

                                                onPressed: (mouse) => {
                                                    if (trackRow.trackLocked) {
                                                        mouse.accepted = false;
                                                        return;
                                                    }
                                                    dragging = true;
                                                    root.selectKeepingViewport(modelData.id);
                                                    clipBlock.isAdjustingFadeIn = true;
                                                    let pt = mapToItem(clipsContainer, mouse.x, mouse.y);
                                                    startPressContainerX = pt.x;
                                                    startFadeSec = clipBlock.visualFadeInSec;
                                                    root.fadeClipId = modelData.id;
                                                    root.fadeLinkId = modelData.linkId || "";
                                                    root.fadeIsIn = true;
                                                    root.fadeSeconds = startFadeSec;
                                                    projectVm.beginFadeEdit(modelData.id, true);
                                                    fadeTooltip.text = "Fade In: " + startFadeSec.toFixed(2) + "s";
                                                    fadeTooltip.targetX = fadeInHandleItem.x + 6;
                                                    fadeTooltip.visible = true;
                                                }

                                                onPositionChanged: (mouse) => {
                                                    if (dragging) {
                                                        let pt = mapToItem(clipsContainer, mouse.x, mouse.y);
                                                        let deltaSec = (pt.x - startPressContainerX) / root.pixelsPerSecond;
                                                        let newSec = Math.max(0.0, Math.min(modelData.durationSeconds, startFadeSec + deltaSec));
                                                        clipBlock.visualFadeInSec = newSec;
                                                        root.fadeSeconds = newSec;
                                                        if (!fadePreviewTimer.running) fadePreviewTimer.start();
                                                        fadeTooltip.text = "Fade In: " + newSec.toFixed(2) + "s";
                                                        fadeTooltip.targetX = fadeInHandleItem.x + 6;
                                                    }
                                                }

                                                onReleased: {
                                                    if (dragging) {
                                                        dragging = false;
                                                        fadeTooltip.visible = false;
                                                        const seconds = clipBlock.visualFadeInSec;
                                                        clipBlock.isAdjustingFadeIn = false;
                                                        root.finishFade(false);
                                                    }
                                                }
                                                onCanceled: {
                                                    dragging = false;
                                                    fadeTooltip.visible = false;
                                                    clipBlock.isAdjustingFadeIn = false;
                                                    root.finishFade(true);
                                                }
                                            }
                                        }

                                        Item {
                                            id: fadeOutHandleItem
                                            objectName: "fadeOutHandle"
                                            property real currentFadeOutSec: clipBlock.visualFadeOutSec
                                            x: Math.max(0, Math.min(clipBlock.width - 14, clipBlock.width - (currentFadeOutSec * root.pixelsPerSecond) - 7))
                                            y: 0
                                            width: 14
                                            height: 14
                                            z: 25
                                            visible: clipBlock.width > 24
                                            opacity: (fadeOutMouseArea.containsMouse || fadeOutMouseArea.dragging || clipMoveMouseArea.containsMouse || currentFadeOutSec > 0) ? 1.0 : 0.0

                                            Behavior on opacity {
                                                NumberAnimation { duration: 120 }
                                            }

                                            Rectangle {
                                                anchors.horizontalCenter: parent.horizontalCenter
                                                y: 2
                                                width: fadeOutMouseArea.containsMouse || fadeOutMouseArea.dragging ? 8 : 6
                                                height: width
                                                radius: width / 2
                                                color: theme.textPrimary
                                                border.color: theme.panelBackground
                                                border.width: 1
                                            
                                                Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                                                Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                                            }

                                            MouseArea {
                                                id: fadeOutMouseArea
                                                anchors.fill: parent
                                                anchors.margins: -4
                                                preventStealing: true
                                                cursorShape: Qt.SizeHorCursor
                                                hoverEnabled: true
                                                property bool dragging: false
                                                property real startPressContainerX: 0
                                                property real startFadeSec: 0

                                                onPressed: (mouse) => {
                                                    if (trackRow.trackLocked) {
                                                        mouse.accepted = false;
                                                        return;
                                                    }
                                                    dragging = true;
                                                    root.selectKeepingViewport(modelData.id);
                                                    clipBlock.isAdjustingFadeOut = true;
                                                    let pt = mapToItem(clipsContainer, mouse.x, mouse.y);
                                                    startPressContainerX = pt.x;
                                                    startFadeSec = clipBlock.visualFadeOutSec;
                                                    root.fadeClipId = modelData.id;
                                                    root.fadeLinkId = modelData.linkId || "";
                                                    root.fadeIsIn = false;
                                                    root.fadeSeconds = startFadeSec;
                                                    projectVm.beginFadeEdit(modelData.id, false);
                                                    fadeTooltip.text = "Fade Out: " + startFadeSec.toFixed(2) + "s";
                                                    fadeTooltip.targetX = fadeOutHandleItem.x + 6;
                                                    fadeTooltip.visible = true;
                                                }

                                                onPositionChanged: (mouse) => {
                                                    if (dragging) {
                                                        let pt = mapToItem(clipsContainer, mouse.x, mouse.y);
                                                        let deltaSec = (startPressContainerX - pt.x) / root.pixelsPerSecond;
                                                        let newSec = Math.max(0.0, Math.min(modelData.durationSeconds, startFadeSec + deltaSec));
                                                        clipBlock.visualFadeOutSec = newSec;
                                                        root.fadeSeconds = newSec;
                                                        if (!fadePreviewTimer.running) fadePreviewTimer.start();
                                                        fadeTooltip.text = "Fade Out: " + newSec.toFixed(2) + "s";
                                                        fadeTooltip.targetX = fadeOutHandleItem.x + 6;
                                                    }
                                                }

                                                onReleased: {
                                                    if (dragging) {
                                                        dragging = false;
                                                        fadeTooltip.visible = false;
                                                        const seconds = clipBlock.visualFadeOutSec;
                                                        clipBlock.isAdjustingFadeOut = false;
                                                        root.finishFade(false);
                                                    }
                                                }
                                                onCanceled: {
                                                    dragging = false;
                                                    fadeTooltip.visible = false;
                                                    clipBlock.isAdjustingFadeOut = false;
                                                    root.finishFade(true);
                                                }
                                            }
                                        }

                                        Rectangle {
                                            id: trimLeftHandle
                                        objectName: "trimLeftHandle"
                                            anchors.left: parent.left
                                            anchors.top: parent.top
                                            anchors.topMargin: 16
                                            anchors.bottom: parent.bottom
                                            width: 6
                                            color: trimLeftMouseArea.containsMouse || trimLeftMouseArea.dragging ? theme.textPrimary : "transparent"
                                            opacity: 0.8
                                            z: 20

                                            MouseArea {
                                                id: trimLeftMouseArea
                                        objectName: "trimLeftMouseArea"
                                                anchors.fill: parent
                                                anchors.leftMargin: -2
                                                anchors.rightMargin: -2
                                                hoverEnabled: true
                                                preventStealing: true
                                                cursorShape: trackRow.trackLocked ? Qt.ForbiddenCursor : Qt.SizeHorCursor
                                                property bool dragging: false
                                                property real startPressContainerX: 0
                                                property real startClipSec: 0
                                                property real startDurSec: 0

                                                onPressed: (mouse) => {
                                                    if (trackRow.trackLocked) {
                                                        mouse.accepted = true;
                                                        return;
                                                    }
                                                    dragging = true;
                                                    clipBlock.isTrimmingLeft = true;
                                                    root.beginTrim();
                                                    let pt = mapToItem(clipsContainer, mouse.x, mouse.y);
                                                    startPressContainerX = pt.x;
                                                    startClipSec = modelData.startSeconds;
                                                    startDurSec = modelData.durationSeconds;
                                                    root.publishMirror(modelData.id, modelData.linkId, 0, 0, 0);
                                                }

                                                onPositionChanged: (mouse) => {
                                                    if (dragging) {
                                                        let pt = mapToItem(clipsContainer, mouse.x, mouse.y);
                                                        let rawStartSec = Math.max(0.0, startClipSec + (pt.x - startPressContainerX) / root.pixelsPerSecond);
                                                        let snappedStartSec = root.snapTrimLeft(rawStartSec, startClipSec + startDurSec, modelData.id);
                                                        let deltaSec = snappedStartSec - startClipSec;
                                                        let maxShrinkSec = startDurSec - 0.1;
                                                        let maxExtendSec = Math.min(startClipSec, modelData.trimLeadSeconds);
                                                        let clampedDeltaSec = Math.max(-maxExtendSec, Math.min(maxShrinkSec, deltaSec));
                                                        clipBlock.visualTrimLeftOffset = clampedDeltaSec * root.pixelsPerSecond;
                                                        root.publishMirror(modelData.id, modelData.linkId, 0, clipBlock.visualTrimLeftOffset, 0);
                                                    }
                                                }

                                                onReleased: {
                                                    root.activeSnapTime = -1;
                                                    root.clearMirror();
                                                    if (dragging) {
                                                        dragging = false;
                                                        let deltaSec = clipBlock.visualTrimLeftOffset / root.pixelsPerSecond;
                                                        let newStartSec = Math.max(0.0, modelData.startSeconds + deltaSec);
                                                        clipBlock.visualTrimLeftOffset = 0;
                                                        clipBlock.isTrimmingLeft = false;
                                                        root.endTrim();
                                                        projectVm.trimClipStart(modelData.id, newStartSec);
                                                    }
                                                }
                                                onCanceled: {
                                                    root.activeSnapTime = -1;
                                                    root.clearMirror();
                                                    dragging = false;
                                                    clipBlock.visualTrimLeftOffset = 0;
                                                    clipBlock.isTrimmingLeft = false;
                                                    root.endTrim();
                                                }
                                            }
                                        
                                            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                                        }

                                        Rectangle {
                                            id: trimRightHandle
                                        objectName: "trimRightHandle"
                                            anchors.right: parent.right
                                            anchors.top: parent.top
                                            anchors.topMargin: 16
                                            anchors.bottom: parent.bottom
                                            width: 6
                                            color: trimRightMouseArea.containsMouse || trimRightMouseArea.dragging ? theme.textPrimary : "transparent"
                                            opacity: 0.8
                                            z: 20

                                            MouseArea {
                                                id: trimRightMouseArea
                                        objectName: "trimRightMouseArea"
                                                anchors.fill: parent
                                                anchors.leftMargin: -2
                                                anchors.rightMargin: -2
                                                hoverEnabled: true
                                                preventStealing: true
                                                cursorShape: trackRow.trackLocked ? Qt.ForbiddenCursor : Qt.SizeHorCursor
                                                property bool dragging: false
                                                property real startPressContainerX: 0
                                                property real startDurSec: 0

                                                onPressed: (mouse) => {
                                                    if (trackRow.trackLocked) {
                                                        mouse.accepted = true;
                                                        return;
                                                    }
                                                    dragging = true;
                                                    clipBlock.isTrimmingRight = true;
                                                    root.beginTrim();
                                                    let pt = mapToItem(clipsContainer, mouse.x, mouse.y);
                                                    startPressContainerX = pt.x;
                                                    startDurSec = modelData.durationSeconds;
                                                    root.publishMirror(modelData.id, modelData.linkId, 0, 0, 0);
                                                }

                                                onPositionChanged: (mouse) => {
                                                    if (dragging) {
                                                        let pt = mapToItem(clipsContainer, mouse.x, mouse.y);
                                                        let rawEndSec = Math.max(modelData.startSeconds + 0.1, modelData.startSeconds + startDurSec + (pt.x - startPressContainerX) / root.pixelsPerSecond);
                                                        let snappedEndSec = root.snapTrimRight(rawEndSec, modelData.startSeconds, modelData.id);
                                                        let newDurSec = Math.max(0.1, snappedEndSec - modelData.startSeconds);
                                                        const maxDurSec = startDurSec + modelData.trimTailSeconds;
                                                        newDurSec = Math.min(maxDurSec, newDurSec);
                                                        clipBlock.visualTrimRightOffset = (newDurSec - startDurSec) * root.pixelsPerSecond;
                                                        root.publishMirror(modelData.id, modelData.linkId, 0, 0, clipBlock.visualTrimRightOffset);
                                                    }
                                                }

                                                onReleased: {
                                                    root.activeSnapTime = -1;
                                                    root.clearMirror();
                                                    if (dragging) {
                                                        dragging = false;
                                                        let deltaSec = clipBlock.visualTrimRightOffset / root.pixelsPerSecond;
                                                        let newDurSec = Math.max(0.1, modelData.durationSeconds + deltaSec);
                                                        clipBlock.visualTrimRightOffset = 0;
                                                        clipBlock.isTrimmingRight = false;
                                                        root.ensureTimelineCapacity(modelData.startSeconds + newDurSec);
                                                        root.endTrim();
                                                        projectVm.trimClipEnd(modelData.id, newDurSec);
                                                    }
                                                }
                                                onCanceled: {
                                                    root.activeSnapTime = -1;
                                                    root.clearMirror();
                                                    root.endTrim();
                                                    dragging = false;
                                                    clipBlock.visualTrimRightOffset = 0;
                                                    clipBlock.isTrimmingRight = false;
                                                }
                                            }
                                        
                                            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                                        }

                                        Rectangle {
                                            id: fadeTooltip
                                            visible: false
                                            property alias text: fadeTooltipText.text
                                            property real targetX: clipBlock.width / 2
                                            x: Math.max(0, Math.min(clipBlock.width - width, targetX - (width / 2)))
                                            anchors.bottom: parent.top
                                            anchors.bottomMargin: 6
                                            width: fadeTooltipText.implicitWidth + 12
                                            height: 20
                                            radius: 3
                                            color: theme.panelHeader
                                            border.color: theme.border
                                            border.width: 1
                                            z: 35

                                            Text {
                                                id: fadeTooltipText
                                                anchors.centerIn: parent
                                                font.pixelSize: 11
                                                font.bold: true
                                                font.family: "Consolas"
                                                color: theme.textPrimary
                                            
                                                Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                                            }
                                        
                                            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                                            Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                                        }
                                    
                                        Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                                        Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                                    }
                                }
                            }
                        
                            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                            Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                        }
                    }
                }

                 
                 
                 
                Item {
                    id: playheadOverlay
                    x: root.scrollContentX + root.headerWidth
                    y: 0
                    width: Math.max(0, timelineCanvas.width - x)
                    height: timelineCanvas.height
                    clip: true
                    z: 290

                    Rectangle {
                        id: snapGuideLine
                        visible: root.activeSnapTime >= 0
                        x: (root.headerWidth + (root.activeSnapTime * root.pixelsPerSecond)) - playheadOverlay.x
                        y: 0
                        width: 1
                        height: timelineCanvas.height
                        color: theme.textPrimary

                        Rectangle {
                            anchors.horizontalCenter: parent.horizontalCenter
                            y: 20
                            width: 7
                            height: 7
                            radius: 3.5
                            color: theme.textPrimary
                            border.color: theme.previewBackground
                            border.width: 1
                        
                            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                            Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                        }
                    
                        Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                    }

                    Item {
                        id: playhead
                        x: (root.headerWidth + (projectVm.currentPositionSeconds * root.pixelsPerSecond)) - playheadOverlay.x
                        y: 0
                        width: 2
                        height: timelineCanvas.height

                    Rectangle {
                        x: 0
                        y: 20
                        width: 1
                        height: parent.height - 20
                        color: theme.textPrimary
                    
                        Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                    }

                    Rectangle {
                        x: 1
                        y: 20
                        width: 1
                        height: parent.height - 20
                        color: theme.border
                    
                        Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                    }

                    Item {
                        id: playheadGrabZone
                        x: -12
                        y: 0
                        width: 25
                        height: 28
                        z: 301

                        Canvas {
                            property color paletteForeground: theme.textPrimary
                            onPaletteForegroundChanged: requestPaint()
                            id: playheadHeadCanvas
                            anchors.centerIn: parent
                            width: 13
                            height: 20
                            renderTarget: Canvas.Image

                            property bool isHovered: playheadMouseArea.containsMouse
                            property bool isPressed: playheadMouseArea.pressed

                            onIsHoveredChanged: requestPaint()
                            onIsPressedChanged: requestPaint()

                            onPaint: {
                                let ctx = getContext("2d");
                                ctx.reset();
                                ctx.imageSmoothingEnabled = true;

                                let w = 12;
                                let h = 19;

                                ctx.beginPath();
                                ctx.moveTo(2.5, 0.5);
                                ctx.lineTo(w - 2.5, 0.5);
                                ctx.arcTo(w - 0.5, 0.5, w - 0.5, 2.5, 2);
                                ctx.lineTo(w - 0.5, 11.5);
                                ctx.lineTo(w / 2, h - 0.5);
                                ctx.lineTo(0.5, 11.5);
                                ctx.lineTo(0.5, 2.5);
                                ctx.arcTo(0.5, 0.5, 2.5, 0.5, 2);
                                ctx.closePath();

                                ctx.fillStyle = isPressed ? theme.textPrimary : (isHovered ? theme.surfaceHover : theme.controlBackground);
                                ctx.fill();

                                ctx.strokeStyle = theme.borderStrong;
                                ctx.lineWidth = 1;
                                ctx.stroke();

                                ctx.beginPath();
                                ctx.moveTo(w / 2, 3);
                                ctx.lineTo(w / 2, 12);
                                ctx.strokeStyle = (isPressed || isHovered) ? theme.borderStrong : theme.textMuted;
                                ctx.lineWidth = 1;
                                ctx.stroke();
                            }
                        }

                        MouseArea {
                            id: playheadMouseArea
                            anchors.fill: parent
                            preventStealing: true
                            cursorShape: Qt.PointingHandCursor
                            property bool wasPlaying: false

                            onWheel: (wheel) => root.handleTimelineWheel(wheel)

                            onPressed: (mouse) => {
                                root.hideEmptyCanvasPill();
                                wasPlaying = projectVm.isPlaying;
                                if (wasPlaying) projectVm.pause();
                                let g = mapToGlobal(mouse.x, mouse.y);
                                root.phBaseGlobalX = g.x;
                                root.phBaseSec = projectVm.currentPositionSeconds;
                                root.scrubActive = true;
                                root.scrubSource = "playhead";
                                root.edgeDir = 0;
                            }

                            onPositionChanged: (mouse) => {
                                if (pressed) {
                                    let g = mapToGlobal(mouse.x, mouse.y);
                                    let vx = g.x - timelineScroll.mapToGlobal(0, 0).x;
                                    root.updateEdgeScroll(vx);
                                    if (root.edgeDir !== 0) {
                                         
                                         
                                        root.phBaseGlobalX = g.x;
                                        root.phBaseSec = projectVm.currentPositionSeconds;
                                        return;
                                    }
                                    let deltaX = g.x - root.phBaseGlobalX;
                                    let rawSec = Math.max(0.0, root.phBaseSec + (deltaX / root.pixelsPerSecond));
                                    let sec = root.snapPlayhead(rawSec);
                                    root.ensureTimelineCapacity(sec);
                                    projectVm.seek(sec);
                                }
                            }

                            onReleased: {
                                root.stopScrub();
                                if (wasPlaying) {
                                    projectVm.play();
                                }
                            }
                            onCanceled: {
                                root.stopScrub();
                                if (wasPlaying) {
                                    projectVm.play();
                                }
                            }
                        }
                    }
                    }
                }
            }
        }

        Rectangle {
            id: timelineScrollFooter
            objectName: "timelineScrollFooter"
            Layout.fillWidth: true
            Layout.preferredHeight: 18
            color: theme.panelHeader

            Rectangle {
                anchors.top: parent.top
                anchors.left: parent.left
                anchors.right: parent.right
                height: 1
                color: theme.border
            }

            function nudgeScroll(dir) {
                const f = timelineScroll.contentItem;
                if (!f) return;
                const view = Math.max(1.0, timelineScroll.width - root.headerWidth);
                let targetX = f.contentX + dir * view * 0.75;
                const maxX = Math.max(0.0, timelineCanvas.width - timelineScroll.width);
                targetX = Math.max(0.0, Math.min(maxX, targetX));
                const visibleSec = (targetX + timelineScroll.width - root.headerWidth) / Math.max(1.0, root.pixelsPerSecond);
                root.ensureTimelineCapacity(visibleSec);
                f.contentX = targetX;
            }
            Timer {
                id: footerScrollRepeat
                interval: 50
                repeat: true
                running: false
                property real dir: 0
                onTriggered: timelineScrollFooter.nudgeScroll(dir)
            }

            Rectangle {
                id: footerArrowLeft
                objectName: "timelineFooterArrowLeft"
                x: 3
                y: 3
                width: 20
                height: parent.height - 6
                radius: 4
                color: footerLeftArea.containsMouse ? theme.surfaceHover : theme.panelBackground
                border.color: theme.border
                border.width: 1

                Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                Text {
                    anchors.centerIn: parent
                    text: "◀"
                    font.pixelSize: 9
                    color: theme.textSecondary

                    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                }
                MouseArea {
                    id: footerLeftArea
                    anchors.fill: parent
                    hoverEnabled: true
                    onPressed: (mouse) => {
                        footerScrollRepeat.dir = -1
                        timelineScrollFooter.nudgeScroll(-1)
                        footerScrollRepeat.restart()
                    }
                    onReleased: footerScrollRepeat.stop()
                    onCanceled: footerScrollRepeat.stop()
                }
            }

            Rectangle {
                id: footerArrowRight
                objectName: "timelineFooterArrowRight"
                x: 26
                y: 3
                width: 20
                height: parent.height - 6
                radius: 4
                color: footerRightArea.containsMouse ? theme.surfaceHover : theme.panelBackground
                border.color: theme.border
                border.width: 1

                Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                Text {
                    anchors.centerIn: parent
                    text: "▶"
                    font.pixelSize: 9
                    color: theme.textSecondary

                    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                }
                MouseArea {
                    id: footerRightArea
                    anchors.fill: parent
                    hoverEnabled: true
                    onPressed: (mouse) => {
                        footerScrollRepeat.dir = 1
                        timelineScrollFooter.nudgeScroll(1)
                        footerScrollRepeat.restart()
                    }
                    onReleased: footerScrollRepeat.stop()
                    onCanceled: footerScrollRepeat.stop()
                }
            }

            ScrollBar {
                id: timelineHScrollBar
                objectName: "timelineHScrollBar"
                orientation: Qt.Horizontal
                policy: ScrollBar.AlwaysOn
                padding: 2
                enabled: timelineCanvas.width > timelineScroll.width + 0.5
                opacity: enabled ? 1.0 : 0.45
                anchors.left: parent.left
                anchors.top: parent.top
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.leftMargin: 51
                anchors.rightMargin: 3
                anchors.topMargin: 1
                anchors.bottomMargin: 2

                background: Rectangle {
                    radius: 3
                    color: theme.panelBackground
                    border.color: theme.border
                    border.width: 1

                    Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                }
                contentItem: Item {
                    Rectangle {
                        anchors.fill: parent
                        anchors.topMargin: 1
                        anchors.bottomMargin: 1
                        radius: 3
                        color: timelineHScrollBar.pressed ? theme.textPrimary
                            : (timelineHScrollBar.hovered ? theme.textSecondary : theme.borderStrong)
                        visible: timelineHScrollBar.enabled

                        Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                    }
                }

                readonly property real contentWidthPx: Math.max(1.0, timelineCanvas.width)
                size: Math.min(1.0, timelineScroll.width / contentWidthPx)

                function syncFromScroll() {
                    const f = timelineScroll.contentItem;
                    if (!f || pressed) return;
                    position = Math.max(0.0, Math.min(1.0 - size, f.contentX / contentWidthPx));
                }
                onPositionChanged: {
                    const f = timelineScroll.contentItem;
                    if (!f || !pressed) return;
                    if ((position + size) > 0.88) {
                        const visibleSec = (f.contentX + timelineScroll.width - root.headerWidth) / Math.max(1.0, root.pixelsPerSecond);
                        root.ensureTimelineCapacity(visibleSec);
                    }
                    const targetX = position * contentWidthPx;
                    if (Math.abs(targetX - f.contentX) > 0.25) f.contentX = targetX;
                }
                onSizeChanged: syncFromScroll()
                onContentWidthPxChanged: syncFromScroll()
                Connections {
                    target: timelineScroll.contentItem
                    function onContentXChanged() { timelineHScrollBar.syncFromScroll(); }
                }
            }
        }
    }

    Item {
        objectName: "timelineEmptyAddTextPill"
        visible: root.emptyPillVisible
        x: Math.max(4, Math.min(root.width - 124, root.emptyPillX - 18))
        y: Math.max(4, Math.min(root.height - 40, root.emptyPillY - 48))
        width: 120
        height: 38

        Controls.DesignButton {
            objectName: "timelineEmptyAddTextButton"
            iconName: "plus"
            text: "Texto"
            tooltip: "Adicionar clipe de texto aqui"
            anchors.centerIn: parent
            onClicked: root.insertTextClipAtPill()
        }
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.RightButton
            objectName: "timelineEmptyAddTextRightArea"
            onClicked: root.insertTextClipAtPill()
        }
    }

    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
    Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
}
