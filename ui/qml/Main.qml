// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import "panels"
import "dialogs"
import "controls" as Controls
import "." as Ui

ApplicationWindow {
    id: window
    FontLoader { source: "fonts/Inter.ttf" }
    readonly property QtObject theme: Ui.Theme
    width: 1280
    height: 720
    minimumWidth: 860
    minimumHeight: 560
    visible: !smokeMode
    title: (projectVm.hasUnsavedChanges ? "• " : "") + projectVm.projectName + " — Editor"
    font.family: theme.fontFamily
    palette.accent: theme.selectedSurface
    palette.light: theme.surfaceHover
    palette.midlight: theme.surfaceHover
    palette.mid: theme.border
    palette.dark: theme.borderStrong
    palette.toolTipBase: theme.panelHeader
    palette.toolTipText: theme.textPrimary
    palette.window: theme.panelBackground
    palette.base: theme.controlBackground
    palette.button: theme.controlBackground
    palette.buttonText: theme.textPrimary
    palette.text: theme.textPrimary
    palette.windowText: theme.textPrimary
    palette.highlight: theme.selectedSurface
    palette.highlightedText: theme.textPrimary
    flags: Qt.Window | Qt.FramelessWindowHint
    color: theme.appBackground
    property string pendingProjectAction: ""
    property bool allowCloseWithoutSaving: false
    readonly property var updateController: typeof updateVm === "undefined" ? null : updateVm
    property bool updateDiscardApproved: false
    readonly property bool updateBusy: updateController && ["preparing", "installing"].indexOf(updateController.state) >= 0
    property bool mediaPanelVisible: true
    property bool inspectorPanelVisible: true
    readonly property bool wideWorkspace: width >= 1280
    property string activePanel: "media"
    property real workspaceRatio: 0.64
    property int visibilityBeforeFullScreen: Window.Windowed

    function toggleFullScreen() {
        if (visibility === Window.FullScreen) {
            if (visibilityBeforeFullScreen === Window.Maximized) showMaximized()
            else showNormal()
        } else {
            visibilityBeforeFullScreen = visibility
            showFullScreen()
        }
    }

    function panelIndex(panel) {
        for (let i = 0; i < topHorizontalSplit.count; ++i) {
            if (topHorizontalSplit.itemAt(i) === panel) return i
        }
        return -1
    }

    function refreshWorkspace() {
        const slots = [mediaPanelSlot, inspectorPanelSlot]
        const show = [mediaPanelVisible || (!wideWorkspace && inspectorPanelVisible), wideWorkspace && inspectorPanelVisible]
        for (let i = 0; i < slots.length; ++i) {
            const index = panelIndex(slots[i])
            if (!show[i] && index >= 0) topHorizontalSplit.takeItem(index)
        }
        if (show[0] && panelIndex(mediaPanelSlot) < 0) topHorizontalSplit.insertItem(0, mediaPanelSlot)
        if (show[1] && panelIndex(inspectorPanelSlot) < 0) topHorizontalSplit.insertItem(topHorizontalSplit.count, inspectorPanelSlot)
    }
    function setMediaPanelVisible(show) {
        mediaPanelVisible = show
        if (show) activePanel = "media"
        else if (!wideWorkspace && inspectorPanelVisible) activePanel = "inspector"
        refreshWorkspace()
    }
    function setInspectorPanelVisible(show) {
        inspectorPanelVisible = show
        if (show) activePanel = "inspector"
        else if (!wideWorkspace && mediaPanelVisible) activePanel = "media"
        refreshWorkspace()
    }
    function restoreWorkspacePanels() {
        mediaPanelVisible = true
        inspectorPanelVisible = true
        refreshWorkspace()
    }
    onWideWorkspaceChanged: {
        if (!wideWorkspace && projectVm.selectedClipId !== "" && inspectorPanelVisible) activePanel = "inspector"
        Qt.callLater(refreshWorkspace)
    }

    Connections {
        target: projectVm
        function onSelectionChanged() {
            if (!window.wideWorkspace && projectVm.selectedClipId !== "") {
                window.inspectorPanelVisible = true
                window.activePanel = "inspector"
                window.refreshWorkspace()
            }
        }
    }

    function runProjectAction(action) {
        pendingProjectAction = "";
        if (action === "new") {
            projectVm.newProject();
        } else if (action === "open") {
            openProjectDialog.open();
        } else if (action === "close") {
            allowCloseWithoutSaving = true;
            window.close();
            allowCloseWithoutSaving = false;
        } else if (action === "update" && updateController && !projectVm.isExporting) {
            updateController.prepareInstall();
        }
    }

    function busyReason() {
        if (projectVm.ioBusy) return "Aguarde: um projeto está sendo salvo ou aberto.";
        if (updateBusy) return "Aguarde a atualização terminar.";
        if (projectVm.isExporting) return "Aguarde a exportação terminar ou cancele-a.";
        return "";
    }
    function requestProjectAction(action) {
        const reason = busyReason();
        if (reason !== "") { showToast(reason); return; }
        if (action === "update") updateDiscardApproved = false;
        if (projectVm.hasUnsavedChanges) {
            pendingProjectAction = action;
            unsavedChangesDialog.open();
        } else {
            runProjectAction(action);
        }
    }

    function focusMediaSearch() {
        setMediaPanelVisible(true)
        Qt.callLater(function() {
            if (mediaPanelVisible && mediaBinPanelLoader.item) {
                mediaBinPanelLoader.item.focusSearch()
            }
        })
    }

    function savePendingProjectAction() {
        if (pendingProjectAction === "") return;
        if (projectVm.hasSavedProjectPath) {
            projectVm.saveCurrentProjectAsync();
        } else {
            unsavedChangesDialog.close();
            saveProjectDialog.open();
        }
    }

    function continueAfterProjectSave() {
        if (projectVm.hasUnsavedChanges) return;
        if (pendingProjectAction === "") return;
        let action = pendingProjectAction;
        Qt.callLater(function() {
            if (pendingProjectAction !== action) return;
            if (unsavedChangesDialog.visible) unsavedChangesDialog.close();
            runProjectAction(action);
        });
    }

    FileDialog {
        id: openProjectDialog
        objectName: "openProjectDialog"
        title: "Abrir Projeto"
        nameFilters: ["Projetos do Editor (*.editorproj *.json)", "Todos os Arquivos (*.*)"]
        onAccepted: {
            projectVm.loadProjectAsync(selectedFile)
        }
    }

    FileDialog {
        id: saveProjectDialog
        objectName: "saveProjectDialog"
        title: "Salvar projeto como"
        fileMode: FileDialog.SaveFile
        nameFilters: ["Projetos do Editor (*.editorproj *.json)"]
        defaultSuffix: "editorproj"
        onAccepted: {
            projectVm.saveProjectAsync(selectedFile)
        }
        onRejected: {
            if (pendingProjectAction !== "") {
                Qt.callLater(function() { unsavedChangesDialog.open(); });
            }
        }
    }

    Connections {
        target: projectVm
        function onProjectSaved() { window.continueAfterProjectSave(); }
    }

    Dialog {
        id: unsavedChangesDialog
        objectName: "unsavedChangesDialog"
        modal: true
        anchors.centerIn: parent
        width: Math.min(480, window.width - 40)
        padding: 20
        standardButtons: DialogButtonBox.NoButton
        background: Rectangle {
            color: theme.panelBackground
            border.color: theme.borderStrong
            radius: theme.smallRadius
        
            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
            Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
        }
        contentItem: ColumnLayout {
            spacing: 12
            Text { font.family: theme.fontFamily;
                text: "Salvar alterações?"
                color: theme.textPrimary
                font.pixelSize: 15
                font.bold: true
                Layout.fillWidth: true
                Layout.minimumWidth: 0
            
                Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
            }
            Text { font.family: theme.fontFamily;
                text: "Este projeto tem alterações que ainda não foram salvas."
                color: theme.textSecondary
                font.pixelSize: 12
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
                Layout.minimumWidth: 0
            
                Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
            }
        }
        footer: Item {
            implicitHeight: 72
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 20
                anchors.rightMargin: 20
                anchors.topMargin: 16
                anchors.bottomMargin: 20
                spacing: 10

            Item { Layout.fillWidth: true }

            Controls.DesignButton {
                id: cancelPendingActionButton
                objectName: "cancelPendingActionButton"
                text: "Cancelar"
                implicitWidth: 84
                implicitHeight: 32
                onClicked: {
                    window.pendingProjectAction = "";
                    unsavedChangesDialog.close();
                }
                
                
            }

            Controls.DesignButton {
                id: discardPendingActionButton
                objectName: "discardPendingActionButton"
                text: "Descartar"
                implicitWidth: 88
                implicitHeight: 32
                onClicked: {
                    let action = window.pendingProjectAction;
                    if (action === "update") window.updateDiscardApproved = true;
                    unsavedChangesDialog.close();
                    if (action === "close" || action === "update")
                        projectVm.discardAutosaveRecovery()
                    window.runProjectAction(action);
                }
                
                
            }

            Controls.DesignButton {
                    primary: true
                id: savePendingActionButton
                objectName: "savePendingActionButton"
                text: "Salvar"
                implicitWidth: 76
                implicitHeight: 32
                highlighted: true
                onClicked: window.savePendingProjectAction()
                
                
            }
            }
        }
    
        enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: theme.popupDuration; easing.type: Easing.OutCubic } }
        exit: Transition { NumberAnimation { property: "opacity"; from: 1; to: 0; duration: theme.popupDuration; easing.type: Easing.InCubic } }
    }

    Dialog {
        id: autosaveRecoveryDialog
        objectName: "autosaveRecoveryDialog"
        modal: true
        closePolicy: Popup.NoAutoClose
        anchors.centerIn: parent
        width: Math.min(460, window.width - 32)
        padding: 18
        standardButtons: DialogButtonBox.NoButton
        background: Rectangle {
            color: theme.panelBackground
            border.color: theme.borderStrong
            radius: theme.smallRadius
        
            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
            Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
        }
        contentItem: ColumnLayout {
            spacing: 8
            Text { font.family: theme.fontFamily;
                text: "Recuperar trabalho?"
                color: theme.textPrimary
                font.pixelSize: 15
                font.bold: true
                Layout.fillWidth: true
            
                Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
            }
            Text { font.family: theme.fontFamily;
                text: "Encontramos um autosave de uma sessão anterior. Você pode recuperar as alterações ou descartar esta versão."
                color: theme.textSecondary
                font.pixelSize: 12
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            
                Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
            }
        }
        footer: RowLayout {
            spacing: 8
            Item { Layout.preferredWidth: 4; Layout.preferredHeight: 52 }

            Item { Layout.fillWidth: true }

            Controls.DesignButton {
                id: discardAutosaveRecoveryButton
                objectName: "discardAutosaveRecoveryButton"
                text: "Descartar"
                implicitWidth: 88
                implicitHeight: 36
                onClicked: {
                    projectVm.discardAutosaveRecovery()
                    autosaveRecoveryDialog.close()
                }
                
                
            }

            Controls.DesignButton {
                    primary: true
                id: recoverAutosaveButton
                objectName: "recoverAutosaveButton"
                text: "Recuperar"
                highlighted: true
                implicitWidth: 92
                implicitHeight: 36
                onClicked: {
                    projectVm.recoverAutosave()
                    if (!projectVm.autosaveRecoveryAvailable)
                        autosaveRecoveryDialog.close()
                }
                
                
            }
            Item { Layout.preferredWidth: 4 }
        }
    
        enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: theme.popupDuration; easing.type: Easing.OutCubic } }
        exit: Transition { NumberAnimation { property: "opacity"; from: 1; to: 0; duration: theme.popupDuration; easing.type: Easing.InCubic } }
    }

     
    function keyboardControlFocused() {
        var f = window.activeFocusItem;
        if (f === null || !f.visualFocus) return false;
        return f.stepSize !== undefined || f.checkable !== undefined;
    }

    function textInputFocused() {
        if (updateBusy) return true;
        var f = window.activeFocusItem;
        if (f === null) return false;
        return f instanceof TextInput || f instanceof TextEdit
            || (typeof TextArea !== "undefined" && f instanceof TextArea);
    }

    onClosing: (close) => {
        if (projectVm.ioBusy) {
            close.accepted = false;
            showToast(busyReason());
        } else if (updateBusy && !allowCloseWithoutSaving) {
            close.accepted = false;
            showToast("Aguarde a atualização terminar.");
        } else if (projectVm.isExporting) {
            close.accepted = false;
            showToast("Aguarde a exportação terminar ou cancele-a antes de fechar.");
        } else if (!allowCloseWithoutSaving && projectVm.hasUnsavedChanges) {
            close.accepted = false;
            requestProjectAction("close");
        }
    }

    Component.onCompleted: {
        if (!wideWorkspace && projectVm.selectedClipId !== "") activePanel = "inspector"
        Qt.callLater(refreshWorkspace)
        if (!smokeMode && projectVm.autosaveRecoveryAvailable)
            autosaveRecoveryDialog.open()
    }

    ExportDialog {
        id: exportDialog
        objectName: "exportDialog"
    }

    Connections {
        target: window.updateController
        function onHelperReady() {
            if ((projectVm.hasUnsavedChanges && !window.updateDiscardApproved) || projectVm.isExporting) {
                window.updateController.abortInstall();
                updatesDialog.open();
                return;
            }
            window.allowCloseWithoutSaving = true;
            window.close();
        }
    }

    Dialog {
        id: updatesDialog
        objectName: "updatesDialog"
        title: "Atualizações do Editor"
        modal: true
        anchors.centerIn: parent
        width: Math.min(500, window.width - 32)
        padding: 20
        background: Rectangle { color: theme.panelBackground; border.color: theme.border; radius: theme.panelRadius }
        contentItem: ColumnLayout {
            spacing: 14
            Text {
                Layout.fillWidth: true
                text: "Atualizações do Editor"
                font.family: theme.fontFamily; font.pixelSize: 16; font.bold: true
                color: theme.textPrimary
            }
            Text {
                Layout.fillWidth: true; wrapMode: Text.Wrap
                text: window.updateController ? window.updateController.message : "Atualizações não configuradas neste build."
                font.family: theme.fontFamily; font.pixelSize: theme.bodySize
                color: theme.textSecondary
            }
            ProgressBar {
                Layout.fillWidth: true
                visible: window.updateController && window.updateController.state === "downloading"
                value: window.updateController ? window.updateController.progress : 0
            }
            ScrollView {
                Layout.fillWidth: true; Layout.preferredHeight: 140
                visible: window.updateController && window.updateController.notes !== ""
                clip: true
                TextArea {
                    text: window.updateController ? window.updateController.notes : ""
                    readOnly: true; textFormat: TextEdit.PlainText; wrapMode: TextEdit.Wrap
                    font.family: theme.fontFamily; font.pixelSize: theme.bodySize
                    color: theme.textPrimary
                    background: Rectangle { color: theme.controlBackground; radius: theme.smallRadius }
                }
            }
            CheckBox {
                objectName: "automaticUpdatesCheckBox"
                text: "Baixar atualizações automaticamente"
                enabled: window.updateController && window.updateController.available
                checked: window.updateController ? window.updateController.automaticDownloads : false
                onToggled: if (window.updateController) window.updateController.automaticDownloads = checked
                font.family: theme.fontFamily; font.pixelSize: theme.bodySize
            }
            Text {
                Layout.fillWidth: true; wrapMode: Text.Wrap
                visible: projectVm.isExporting
                text: "A instalação ficará disponível após o fim da exportação."
                color: theme.warning; font.pixelSize: theme.bodySize
            }
            RowLayout {
                Layout.fillWidth: true
                Controls.DesignButton {
                    objectName: "checkUpdatesButton"
                    text: "Verificar"
                    enabled: window.updateController && window.updateController.available
                        && ["checking", "downloading", "verifying", "preparing", "installing", "ready"].indexOf(window.updateController.state) < 0
                    onClicked: window.updateController.retry()
                }
                Controls.DesignButton {
                    text: "Cancelar"
                    visible: window.updateController && ["checking", "downloading"].indexOf(window.updateController.state) >= 0
                    onClicked: window.updateController.cancel()
                }
                Item { Layout.fillWidth: true }
                Controls.DesignButton {
                    text: "Depois"
                    onClicked: updatesDialog.close()
                }
            }
            Controls.DesignButton {
                objectName: "installUpdateButton"
                Layout.fillWidth: true
                primary: true; text: "Reiniciar e atualizar"
                visible: window.updateController && window.updateController.state === "ready"
                enabled: !projectVm.isExporting
                onClicked: { updatesDialog.close(); window.requestProjectAction("update"); }
            }
        }
    }

    Dialog {
        anchors.centerIn: parent
        modal: true
        closePolicy: Popup.NoAutoClose
        visible: window.updateController && window.updateController.state === "preparing"
        title: "Preparando instalação…"
        standardButtons: Dialog.NoButton
        background: Rectangle { color: theme.panelBackground; border.color: theme.border; radius: theme.smallRadius }
    }

    Dialog {
        id: hardwareDialog
        objectName: "hardwareDialog"
        title: "GPU e codecs"
        modal: true
        anchors.centerIn: parent
        width: Math.min(760, parent ? parent.width - 32 : 760)
        height: Math.min(660, parent ? parent.height - 32 : 660)
        padding: 0
        background: Rectangle {
            color: theme.panelBackground
            border.color: theme.border
            radius: theme.smallRadius
        
            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
            Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
        }
        contentItem: Loader {
            anchors.fill: parent
            active: hardwareDialog.visible
            sourceComponent: Component {
                DiagnosticPanel {
                    implicitWidth: 720
                    implicitHeight: 480
                }
            }
        }
    
        enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: theme.popupDuration; easing.type: Easing.OutCubic } }
        exit: Transition { NumberAnimation { property: "opacity"; from: 1; to: 0; duration: theme.popupDuration; easing.type: Easing.InCubic } }
    }

    ProjectPropertiesDialog {
        id: projectPropsDialog
        objectName: "projectPropertiesDialog"
    }

    component WorkspaceMenuItem: MenuItem {

        readonly property QtObject theme: Ui.Theme
        id: entry
        property string iconName: ""
        property string shortcutLabel: ""
        implicitHeight: 34
        leftPadding: 10
        rightPadding: 10
        indicator: null
        contentItem: RowLayout {
            spacing: 12
            Controls.DesignIcon {
                name: entry.iconName
                color: entry.enabled ? theme.textSecondary : theme.textMuted
                opacity: entry.enabled ? 1 : 0.5
            
                Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
            }
            Text {
                Layout.fillWidth: true
                text: entry.text
                font.family: theme.fontFamily
                font.pixelSize: 11
                color: entry.enabled ? theme.textPrimary : theme.textMuted
                opacity: entry.enabled ? 1 : 0.6
            
                Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
            }
            Text {
                visible: entry.shortcutLabel !== ""
                text: entry.shortcutLabel
                font.family: theme.fontFamily
                font.pixelSize: 10
                color: theme.textMuted
            
                Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
            }
            Controls.DesignIcon {
                visible: entry.checkable
                name: "check"
                opacity: entry.checked ? 1 : 0
                color: theme.textPrimary
            
                Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
            }
        }
        background: Rectangle {
            radius: 5
            color: entry.enabled && (entry.highlighted || entry.hovered) ? theme.surfaceHover : "transparent"
            border.width: entry.activeFocus ? 1 : 0
            border.color: theme.focusColor
        
            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
            Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
        }
    }

    component WorkspaceMenuHeading: MenuSeparator {

        readonly property QtObject theme: Ui.Theme
        property string title: ""
        implicitHeight: 28
        padding: 0
        contentItem: Text {
            text: parent.title
            leftPadding: 10
            topPadding: 9
            font.family: theme.fontFamily
            font.pixelSize: 9
            font.weight: Font.DemiBold
            color: theme.textMuted
        
            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
        }
        background: Item {}
    }

    Menu {
        id: projectMenu
        objectName: "projectMenu"
        parent: projectOptionsButton
        y: projectOptionsButton.height + 8
        width: 292
        padding: 8
        spacing: 2
        background: Rectangle {
            color: theme.panelBackground
            border.color: theme.borderStrong
            border.width: 1
            radius: 10
        
            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
            Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
        }
        WorkspaceMenuHeading { title: "PROJETO" }
        WorkspaceMenuItem {
            objectName: "updatesMenuItem"
            text: window.updateController && window.updateController.state === "ready" ? "Atualização pronta para instalar" : "Atualizações…"
            iconName: "restore"
            onTriggered: updatesDialog.open()
        }
        WorkspaceMenuItem {
            text: "Salvar como..."
            iconName: "save"
            onTriggered: saveProjectDialog.open()
        }
        WorkspaceMenuItem {
            objectName: "projectPropertiesMenuItem"
            text: "Propriedades do projeto"
            iconName: "inspector"
            shortcutLabel: "Alt+Enter"
            onTriggered: projectPropsDialog.open()
        }
        WorkspaceMenuHeading { title: "PAINÉIS" }
        WorkspaceMenuItem {
            objectName: "toggleMediaPanelMenuItem"
            text: window.mediaPanelVisible ? "Ocultar mídia" : "Mostrar mídia"
            iconName: "folder"
            shortcutLabel: "Ctrl+1"
            onTriggered: window.setMediaPanelVisible(!window.mediaPanelVisible)
        }
        WorkspaceMenuItem {
            objectName: "toggleInspectorPanelMenuItem"
            text: window.inspectorPanelVisible ? "Ocultar propriedades" : "Mostrar propriedades"
            iconName: "inspector"
            shortcutLabel: "Ctrl+2"
            onTriggered: window.setInspectorPanelVisible(!window.inspectorPanelVisible)
        }
        WorkspaceMenuItem {
            objectName: "restorePanelsMenuItem"
            text: "Restaurar painéis"
            iconName: "restore"
            enabled: !window.mediaPanelVisible || !window.inspectorPanelVisible
            onTriggered: window.restoreWorkspacePanels()
        }
        WorkspaceMenuHeading { title: "APARÊNCIA" }
        WorkspaceMenuItem {
            objectName: "fullScreenMenuItem"
            text: "Tela cheia"
            iconName: "fit"
            shortcutLabel: "F11"
            checkable: true
            checked: window.visibility === Window.FullScreen
            onTriggered: { window.toggleFullScreen(); checked = Qt.binding(() => window.visibility === Window.FullScreen) }
        }
        WorkspaceMenuItem {
            objectName: "darkThemeMenuItem"
            text: "Tema escuro"
            iconName: "moon"
            checkable: true
            checked: projectVm.themeMode === "dark"
            onTriggered: { projectVm.setThemeMode("dark"); checked = Qt.binding(() => projectVm.themeMode === "dark") }
        }
        WorkspaceMenuItem {
            objectName: "lightThemeMenuItem"
            text: "Tema claro"
            iconName: "sun"
            checkable: true
            checked: projectVm.themeMode === "light"
            onTriggered: { projectVm.setThemeMode("light"); checked = Qt.binding(() => projectVm.themeMode === "light") }
        }
        WorkspaceMenuHeading { title: "SISTEMA" }
        WorkspaceMenuItem {
            objectName: "hardwareDiagnosticsMenuItem"
            text: "GPU e codecs"
            iconName: "chip"
            onTriggered: hardwareDialog.open()
        }
    
        popupType: Popup.Item
        enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: theme.popupDuration; easing.type: Easing.OutCubic } }
        exit: Transition { NumberAnimation { property: "opacity"; from: 1; to: 0; duration: theme.popupDuration; easing.type: Easing.InCubic } }
    }

    Shortcut {
        sequence: "Alt+Return"
        enabled: !window.updateBusy
        onActivated: projectPropsDialog.open()
    }
    Shortcut {
        sequence: "F11"
        enabled: !window.updateBusy
        onActivated: window.toggleFullScreen()
    }
    Shortcut {
        sequence: "Space"
        enabled: !window.textInputFocused() && !window.keyboardControlFocused()
        onActivated: projectVm.togglePlay()
    }
    Shortcut {
        sequences: ["Ctrl+Z", StandardKey.Undo]
        enabled: !window.textInputFocused()
        onActivated: projectVm.undo()
    }
    Shortcut {
        sequences: ["Ctrl+Y", "Ctrl+Shift+Z", StandardKey.Redo]
        enabled: !window.textInputFocused()
        onActivated: projectVm.redo()
    }
    Shortcut {
        sequence: "S"
        enabled: !window.textInputFocused()
        onActivated: projectVm.splitAtPlayhead()
    }
    Shortcut {
        sequence: "U"
        enabled: !window.textInputFocused()
        onActivated: projectVm.unlinkSelectedClip()
    }
    Shortcut {
        sequence: "C"
        enabled: !window.textInputFocused()
        onActivated: {
            if (timelinePanel) {
                timelinePanel.activeTool = (timelinePanel.activeTool === "razor" ? "select" : "razor");
            }
        }
    }
    Shortcut {
        sequence: "V"
        enabled: !window.textInputFocused()
        onActivated: {
            if (timelinePanel) {
                timelinePanel.activeTool = "select";
            }
        }
    }
    Shortcut {
        sequence: "Delete"
        enabled: !window.textInputFocused()
        onActivated: projectVm.deleteSelectedClip()
    }
    Shortcut {
        sequence: "Shift+Delete"
        enabled: !window.textInputFocused()
        onActivated: projectVm.rippleDeleteSelectedClip()
    }
    Shortcut {
        sequence: "Ctrl+D"
        enabled: !window.textInputFocused()
        onActivated: projectVm.duplicateSelectedClip()
    }
    Shortcut {
        sequence: "Ctrl+C"
        enabled: !window.textInputFocused()
        onActivated: projectVm.copySelectedClip()
    }
    Shortcut {
        sequence: "Ctrl+V"
        enabled: !window.textInputFocused()
        onActivated: projectVm.pasteClipAtPlayhead()
    }
    Shortcut {
        sequence: "Backspace"
        enabled: !window.textInputFocused()
        onActivated: projectVm.deleteSelectedClip()
    }
    Shortcut {
        sequence: "Left"
        enabled: !window.textInputFocused() && !window.keyboardControlFocused()
        onActivated: projectVm.stepFrame(-1)
    }
    Shortcut {
        sequence: "Right"
        enabled: !window.textInputFocused() && !window.keyboardControlFocused()
        onActivated: projectVm.stepFrame(1)
    }
    Shortcut {
        sequence: "Shift+Left"
        enabled: !window.textInputFocused() && !window.keyboardControlFocused()
        onActivated: projectVm.stepFrame(-10)
    }
    Shortcut {
        sequence: "Shift+Right"
        enabled: !window.textInputFocused() && !window.keyboardControlFocused()
        onActivated: projectVm.stepFrame(10)
    }
    Shortcut {
        sequence: "Ctrl+Left"
        enabled: !window.textInputFocused() && !window.keyboardControlFocused()
        onActivated: projectVm.stepFrame(-Math.max(1, Math.round(projectVm.projectFps)))
    }
    Shortcut {
        sequence: "Ctrl+Right"
        enabled: !window.textInputFocused() && !window.keyboardControlFocused()
        onActivated: projectVm.stepFrame(Math.max(1, Math.round(projectVm.projectFps)))
    }
    Shortcut {
        sequence: "Ctrl+E"
        enabled: !window.updateBusy
        onActivated: exportDialog.open()
    }
    Shortcut {
        sequence: "Ctrl+N"
        enabled: !window.updateBusy
        onActivated: window.requestProjectAction("new")
    }
    Shortcut {
        sequence: "Ctrl+O"
        enabled: !window.updateBusy
        onActivated: window.requestProjectAction("open")
    }
    Shortcut {
        sequence: "Ctrl+S"
        enabled: !window.updateBusy
        onActivated: {
            if (projectVm.hasSavedProjectPath) projectVm.saveCurrentProjectAsync()
            else saveProjectDialog.open()
        }
    }
    Shortcut {
        sequence: "Ctrl+Shift+S"
        enabled: !window.updateBusy
        onActivated: saveProjectDialog.open()
    }
    Shortcut {
        sequence: "Ctrl+F"
        enabled: !window.updateBusy
        onActivated: window.focusMediaSearch()
    }
    Shortcut {
        sequence: "Ctrl+1"
        enabled: !window.textInputFocused()
        onActivated: window.setMediaPanelVisible(window.wideWorkspace ? !window.mediaPanelVisible : !(window.activePanel === "media" && window.mediaPanelVisible))
    }
    Shortcut {
        sequence: "Ctrl+2"
        enabled: !window.textInputFocused()
        onActivated: window.setInspectorPanelVisible(window.wideWorkspace ? !window.inspectorPanelVisible : !(window.activePanel === "inspector" && window.inspectorPanelVisible))
    }

    ColumnLayout {
        anchors.fill: parent
        enabled: !window.updateBusy
        spacing: 0

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 56
            color: theme.panelHeader
            border.color: theme.border
            border.width: 1

            MouseArea {
                anchors.fill: parent
                z: -1
                onPressed: window.startSystemMove()
                onDoubleClicked: {
                    if (window.visibility === Window.Maximized) {
                        window.showNormal()
                    } else {
                        window.showMaximized()
                    }
                }
            }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: 0
                spacing: 8

                RowLayout {
                    spacing: 7

                    Canvas {
                            property color paletteForeground: theme.textPrimary
                            onPaletteForegroundChanged: requestPaint()
                        width: 14
                        height: 14
                        onPaint: {
                            var ctx = getContext("2d");
                            ctx.reset();
                            ctx.fillStyle = theme.textPrimary;

                            ctx.fillRect(0, 0, 4, 14);
                            ctx.beginPath();
                            ctx.moveTo(7, 2);
                            ctx.lineTo(14, 7);
                            ctx.lineTo(7, 12);
                            ctx.closePath();
                            ctx.fill();
                        }
                    }

                    Text { font.family: theme.fontFamily;
                        text: "Editor"
                        font.pixelSize: 12
                        font.bold: true
                        font.letterSpacing: 0
                        color: theme.textPrimary
                    
                        Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                    }
                }

                Rectangle {
                    width: 1
                    height: 14
                    color: theme.border
                
                    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                }

                Controls.DesignButton {
                    flat: true
                    text: "Novo"
                    implicitHeight: 36
                    onClicked: window.requestProjectAction("new")
                    
                    
                }

                Controls.DesignButton {
                    flat: true
                    text: "Abrir"
                    objectName: "openProjectButton"
                    implicitHeight: 36
                    onClicked: window.requestProjectAction("open")
                    
                    
                }

                Controls.DesignButton {
                    flat: true
                    text: "Salvar"
                    objectName: "saveProjectButton"
                    implicitHeight: 36
                    onClicked: {
                        if (projectVm.hasSavedProjectPath) projectVm.saveCurrentProjectAsync()
                        else saveProjectDialog.open()
                    }
                    
                    
                }

                Controls.DesignButton {
                    flat: true
                    iconName: "undo"
                    implicitWidth: 36
                    implicitHeight: 36
                    enabled: projectVm.canUndo
                    tooltip: "Desfazer · Ctrl+Z"
                    onClicked: projectVm.undo()
                    
                    
                }

                Controls.DesignButton {
                    flat: true
                    iconName: "redo"
                    implicitWidth: 36
                    implicitHeight: 36
                    enabled: projectVm.canRedo
                    tooltip: "Refazer · Ctrl+Y"
                    onClicked: projectVm.redo()
                    
                    
                }

                Controls.DesignButton {
                    flat: true
                    iconName: "more"
                    id: projectOptionsButton
                    objectName: "projectMenuButton"
                    implicitWidth: 36
                    implicitHeight: 36
                    tooltip: "Projeto e painéis"
                    onClicked: projectMenu.open()
                    
                    
                }

                Rectangle {
                    width: 1
                    height: 14
                    color: theme.border
                
                    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                }

                Controls.DesignButton {
                    flat: true
                    primary: true
                    text: "Exportar"
                    objectName: "exportButton"
                    implicitHeight: 30
                    implicitWidth: 104
                    onClicked: exportDialog.open()
                    
                    
                }

                Item { Layout.fillWidth: true }

                Rectangle {
                    width: 1
                    height: 20
                    color: theme.border
                
                    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                }

                RowLayout {
                    spacing: 0

                    Controls.DesignButton {
                    flat: true
                    iconName: "minus"
                    tooltip: "Minimizar"
                        implicitWidth: 38
                        implicitHeight: 38
                        onClicked: window.showMinimized()
                        
                        
                    }

                    Controls.DesignButton {
                    flat: true
                    iconName: "maximize"
                    tooltip: "Maximizar"
                        implicitWidth: 38
                        implicitHeight: 38
                        onClicked: {
                            if (window.visibility === Window.Maximized) {
                                window.showNormal()
                            } else {
                                window.showMaximized()
                            }
                        }
                        
                        
                    }

                    Controls.DesignButton {
                    flat: true
                    iconName: "close"
                    tooltip: "Fechar"
                        implicitWidth: 44
                        implicitHeight: 38
                        onClicked: window.close()
                        
                        
                    }
                }
            }
        
            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
            Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
        }

        SplitView {
            id: mainVerticalSplit
            objectName: "mainVerticalSplit"
            Layout.margins: 6
            onResizingChanged: {
                if (!resizing && height > 0) {
                    window.workspaceRatio = topHorizontalSplit.height / height
                    topHorizontalSplit.SplitView.preferredHeight = Qt.binding(function() { return Math.max(240, Math.min(mainVerticalSplit.height - 188, mainVerticalSplit.height * window.workspaceRatio)) })
                }
            }
            Layout.fillWidth: true
            Layout.fillHeight: true
            orientation: Qt.Vertical

            handle: Rectangle {
                implicitHeight: 8
                color: theme.appBackground

                Rectangle {
                    anchors.centerIn: parent
                    width: parent.width
                    height: 1
                    color: SplitHandle.pressed ? theme.textPrimary : (SplitHandle.hovered ? theme.borderStrong : theme.controlBackground)
                
                    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                }

                Rectangle {
                    anchors.centerIn: parent
                    width: 36
                    height: 2
                    radius: 1
                    color: SplitHandle.pressed ? theme.textPrimary : (SplitHandle.hovered ? theme.textMuted : theme.border)
                
                    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                }
            
                Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
            }

            SplitView {
                id: topHorizontalSplit
                objectName: "topHorizontalSplit"
                SplitView.preferredHeight: Math.max(240, Math.min(mainVerticalSplit.height - 188, mainVerticalSplit.height * window.workspaceRatio))
                SplitView.minimumHeight: 240
                orientation: Qt.Horizontal

                handle: Rectangle {
                    implicitWidth: 8
                    color: theme.appBackground

                    Rectangle {
                        anchors.centerIn: parent
                        width: 1
                        height: parent.height
                        color: SplitHandle.pressed ? theme.textPrimary : (SplitHandle.hovered ? theme.borderStrong : theme.controlBackground)
                    
                        Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                    }

                    Rectangle {
                        anchors.centerIn: parent
                        width: 2
                        height: 36
                        radius: 1
                        color: SplitHandle.pressed ? theme.textPrimary : (SplitHandle.hovered ? theme.textMuted : theme.border)
                    
                        Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                    }
                
                    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                }

                Item {
                    id: mediaPanelSlot
                    objectName: "mediaPanelSlot"
                    clip: true
                    visible: window.mediaPanelVisible || (!window.wideWorkspace && window.inspectorPanelVisible)
                    SplitView.preferredWidth: window.wideWorkspace ? 248 : 272
                    SplitView.minimumWidth: 248
                    SplitView.maximumWidth: 400

                    ColumnLayout {
                        anchors.fill: parent
                        spacing: 0
                        RowLayout {
                            visible: !window.wideWorkspace
                            Layout.fillWidth: true
                            Layout.preferredHeight: 38
                            spacing: 4
                            Controls.DesignButton { objectName: "mediaTabButton"; Layout.fillWidth: true; flat: true; selected: window.activePanel === "media"; text: "Mídia"; onClicked: window.setMediaPanelVisible(true) }
                            Controls.DesignButton { objectName: "inspectorTabButton"; Layout.fillWidth: true; flat: true; selected: window.activePanel === "inspector"; text: "Propriedades"; onClicked: window.setInspectorPanelVisible(true) }
                        }
                        Item {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            Loader {
                                id: mediaBinPanelLoader
                                objectName: "mediaBinPanelLoader"
                                anchors.fill: parent
                                visible: window.mediaPanelVisible && (window.wideWorkspace || window.activePanel === "media")
                                sourceComponent: Component { MediaBinPanel { objectName: "mediaBinPanel" } }
                            }
                            Item { id: compactInspectorHost; anchors.fill: parent; visible: !window.wideWorkspace && window.inspectorPanelVisible && window.activePanel === "inspector" }
                        }
                    }
                }

                PlayerPanel {
                    objectName: "playerPanel"
                    timelineController: timelinePanel
                    SplitView.fillWidth: true
                    SplitView.minimumWidth: 460
                }

                Item {
                    id: inspectorPanelSlot
                    objectName: "inspectorPanelSlot"
                    clip: true
                    visible: window.wideWorkspace && window.inspectorPanelVisible
                    SplitView.preferredWidth: 288
                    SplitView.minimumWidth: 272
                    SplitView.maximumWidth: 440

                    Loader {
                        id: inspectorPanelLoader
                        parent: window.wideWorkspace ? inspectorPanelSlot : compactInspectorHost
                        objectName: "inspectorPanelLoader"
                        anchors.fill: parent
                        visible: window.inspectorPanelVisible && (window.wideWorkspace || window.activePanel === "inspector")
                        sourceComponent: Component {
                            InspectorPanel {
                                objectName: "inspectorPanel"
                            }
                        }
                    }
                }
            }

            TimelinePanel {
                id: timelinePanel
                objectName: "timelinePanel"
                SplitView.fillHeight: true
                SplitView.minimumHeight: 180
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 28
            color: theme.appBackground
            border.color: theme.controlBackground
            border.width: 1

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 14
                anchors.rightMargin: 14
                spacing: 8

                RowLayout {
                    spacing: 6
                    Rectangle {
                        width: 6
                        height: 6
                        radius: 3
                        color: projectVm.hasUnsavedChanges ? theme.warning : theme.borderStrong
                    
                        Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                    }
                    Text { font.family: theme.fontFamily;
                        text: projectVm.projectName
                        Layout.maximumWidth: Math.max(100, window.width * 0.3)
                        elide: Text.ElideRight
                        font.pixelSize: 11
                        font.bold: true
                        color: theme.textSecondary
                    
                        Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                    }
                }



                Controls.DesignButton {
                    objectName: "updateReadyButton"
                    visible: window.updateController && window.updateController.state === "ready"
                    text: "Atualização pronta"
                    tooltip: "Reiniciar e atualizar quando terminar seu trabalho"
                    onClicked: updatesDialog.open()
                }
                Rectangle { visible: window.width >= 1100; width: 1; height: 12; color: theme.surfaceHover
                    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                }

                Text { font.family: theme.fontFamily;
                    visible: window.width >= 1100
                    Layout.fillWidth: true
                    text: projectVm.statusMessage !== "" ? projectVm.statusMessage : projectVm.autosaveStatus
                    font.pixelSize: 11
                    color: projectVm.statusMessage !== "" ? theme.textSecondary : theme.textMuted
                    elide: Text.ElideRight
                
                    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                }

                Text { font.family: theme.fontFamily;
                    visible: window.width >= 1100
                    text: "por Pinho"
                    font.pixelSize: 11
                    color: theme.textMuted

                    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                }

                Rectangle { visible: window.width >= 1100; width: 1; height: 12; color: theme.surfaceHover
                    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                }

                RowLayout {
                    spacing: 6
                    Rectangle {
                        width: 5
                        height: 5
                        radius: 2.5
                        color: theme.textMuted
                    
                        Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                    }
                    Text { font.family: theme.fontFamily;
                        text: projectVm.projectWidth + "×" + projectVm.projectHeight + " · " +
                              (Math.round(projectVm.projectFps * 1000) / 1000) + " fps"
                        font.pixelSize: 11
                        font.bold: true
                        color: theme.textMuted
                    
                        Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
                    }
                }
            }
        
            Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
            Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
        }
    }

    MouseArea {
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        width: 5
        z: 999
        visible: window.visibility !== Window.Maximized && window.visibility !== Window.FullScreen
        cursorShape: Qt.SizeHorCursor
        onPressed: window.startSystemResize(Qt.LeftEdge)
    }
    MouseArea {
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        width: 5
        z: 999
        visible: window.visibility !== Window.Maximized && window.visibility !== Window.FullScreen
        cursorShape: Qt.SizeHorCursor
        onPressed: window.startSystemResize(Qt.RightEdge)
    }
    MouseArea {
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        height: 5
        z: 999
        visible: window.visibility !== Window.Maximized && window.visibility !== Window.FullScreen
        cursorShape: Qt.SizeVerCursor
        onPressed: window.startSystemResize(Qt.TopEdge)
    }
    MouseArea {
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        height: 5
        z: 999
        visible: window.visibility !== Window.Maximized && window.visibility !== Window.FullScreen
        cursorShape: Qt.SizeVerCursor
        onPressed: window.startSystemResize(Qt.BottomEdge)
    }

    MouseArea {
        anchors.left: parent.left
        anchors.top: parent.top
        width: 10
        height: 10
        z: 1000
        visible: window.visibility !== Window.Maximized && window.visibility !== Window.FullScreen
        cursorShape: Qt.SizeFDiagCursor
        onPressed: window.startSystemResize(Qt.LeftEdge | Qt.TopEdge)
    }
    MouseArea {
        anchors.right: parent.right
        anchors.top: parent.top
        width: 10
        height: 10
        z: 1000
        visible: window.visibility !== Window.Maximized && window.visibility !== Window.FullScreen
        cursorShape: Qt.SizeBDiagCursor
        onPressed: window.startSystemResize(Qt.RightEdge | Qt.TopEdge)
    }
    MouseArea {
        anchors.left: parent.left
        anchors.bottom: parent.bottom
        width: 10
        height: 10
        z: 1000
        visible: window.visibility !== Window.Maximized && window.visibility !== Window.FullScreen
        cursorShape: Qt.SizeBDiagCursor
        onPressed: window.startSystemResize(Qt.LeftEdge | Qt.BottomEdge)
    }
    MouseArea {
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        width: 10
        height: 10
        z: 1000
        visible: window.visibility !== Window.Maximized && window.visibility !== Window.FullScreen
        cursorShape: Qt.SizeFDiagCursor
        onPressed: window.startSystemResize(Qt.RightEdge | Qt.BottomEdge)
    }

    Rectangle {
        anchors.fill: parent
        color: "transparent"
        border.color: theme.border
        border.width: (window.visibility === Window.Maximized || window.visibility === Window.FullScreen) ? 0 : 1
        z: 998
        enabled: false
    
        Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
        Behavior on border.color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }
    }

    Behavior on color { enabled: theme.animationsEnabled; ColorAnimation { duration: theme.motionDuration; easing.type: Easing.OutCubic } }

    property string toastText: ""
    function showToast(message) {
        if (!message || message === "") return;
        toastText = message;
        toastTimer.restart();
    }
    Connections {
        target: projectVm
        function onStatusMessageChanged() {
            if (window.width < 1100 && projectVm.statusMessage !== "") window.showToast(projectVm.statusMessage);
        }
    }
    Timer { id: toastTimer; interval: 4000; onTriggered: window.toastText = "" }
    Rectangle {
        objectName: "statusToast"
        visible: window.toastText !== ""
        z: 1000
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 48
        width: Math.min(parent.width - 48, toastLabel.implicitWidth + 32)
        height: toastLabel.implicitHeight + 16
        radius: theme.smallRadius
        color: theme.panelHeader
        border.color: theme.borderStrong
        Text {
            id: toastLabel
            anchors.centerIn: parent
            width: Math.min(implicitWidth, parent.parent.width - 80)
            text: window.toastText
            wrapMode: Text.Wrap
            horizontalAlignment: Text.AlignHCenter
            font.family: theme.fontFamily
            font.pixelSize: theme.bodySize
            color: theme.textPrimary
        }
        MouseArea { anchors.fill: parent; onClicked: window.toastText = "" }
    }
}
