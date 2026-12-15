// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ".." as Ui
import "../controls" as Controls

Dialog {
    id: root
    readonly property QtObject theme: Ui.Theme
    property var controller: null
    property bool exporting: false
    signal installRequested()

    readonly property string updateState: controller ? controller.state : "disabled"
    readonly property string newVersion: controller && controller.version ? controller.version : ""
    readonly property string currentVersion: controller && controller.currentVersion ? controller.currentVersion : ""
    readonly property bool busy: ["checking", "downloading", "verifying"].indexOf(updateState) >= 0
    readonly property bool hasUpdate: newVersion !== "" && ["available", "downloading", "verifying", "paused", "ready"].indexOf(updateState) >= 0
    readonly property var noteBlocks: parseNotes(controller && controller.notes ? controller.notes : "")

    modal: true
    anchors.centerIn: parent
    width: Math.min(460, parent ? parent.width - 32 : 460)
    padding: 0
    closePolicy: Popup.CloseOnEscape

    Overlay.modal: Rectangle { color: theme.isLight ? "#66000000" : "#99000000" }

    background: Rectangle {
        color: theme.panelBackground
        border.color: theme.border
        border.width: 1
        radius: 12
    }

    function headline() {
        if (updateState === "ready") return "Atualização pronta"
        if (hasUpdate) return "Nova versão disponível"
        if (updateState === "checking") return "Procurando atualizações…"
        if (updateState === "current") return "Você está atualizado"
        if (updateState === "error") return "Não foi possível atualizar"
        if (updateState === "disabled") return "Atualizações indisponíveis"
        return "Atualizações do Editor"
    }

    function subtitle() {
        if (updateState === "ready") return "Reinicie o editor para concluir a instalação."
        if (updateState === "downloading") return "Baixando em segundo plano…"
        if (updateState === "verifying") return "Conferindo a assinatura digital…"
        if (hasUpdate) return "Uma nova versão do Editor foi publicada."
        return controller ? controller.message : "Atualizações não configuradas neste build."
    }

    function escapeHtml(text) {
        return text.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;")
    }

    function inlineMarkup(text) {
        let t = text.replace(/!\[[^\]]*\]\([^)]*\)/g, "")
                    .replace(/\[([^\]]+)\]\([^)]*\)/g, "$1")
                    .replace(/<[^>]*>/g, "")
        t = escapeHtml(t)
        t = t.replace(/\*\*([^*]+)\*\*/g, "<b>$1</b>")
             .replace(/`([^`]+)`/g, "<b>$1</b>")
        return t.trim()
    }

    // Converte as notas da release (Markdown) em blocos simples; ignora as
    // seções de instalação e código-fonte, que não interessam dentro do app.
    function parseNotes(markdown) {
        const blocks = []
        let skip = false
        const rows = markdown.replace(/\r\n/g, "\n").split("\n")
        for (let i = 0; i < rows.length; ++i) {
            const line = rows[i].trim()
            if (line === "" || /^#\s/.test(line) || /^##\s/.test(line)) continue
            const heading = line.match(/^#{3,6}\s+(.*)$/)
            if (heading) {
                skip = /instala|c[oó]digo|fonte|source|sha/i.test(heading[1])
                if (!skip) blocks.push({ kind: "heading", text: inlineMarkup(heading[1]) })
                continue
            }
            if (skip) continue
            const item = line.match(/^[-*+]\s+(.*)$/) || line.match(/^\d+[.)]\s+(.*)$/)
            const text = inlineMarkup(item ? item[1] : line)
            if (text !== "") blocks.push({ kind: item ? "item" : "text", text: text })
        }
        return blocks
    }

    contentItem: ColumnLayout {
        spacing: 0

        // Cabeçalho
        RowLayout {
            Layout.fillWidth: true
            Layout.margins: 22
            Layout.bottomMargin: 16
            spacing: 14
            Rectangle {
                Layout.preferredWidth: 44; Layout.preferredHeight: 44
                radius: 22
                color: theme.actionBackground
                Controls.DesignIcon {
                    anchors.centerIn: parent
                    width: 22; height: 22
                    name: root.updateState === "ready" || root.updateState === "current" ? "check" : "download"
                    color: theme.actionForeground
                }
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 4
                Text {
                    Layout.fillWidth: true
                    text: root.headline()
                    font.family: theme.fontFamily; font.pixelSize: 17; font.weight: Font.DemiBold
                    color: theme.textPrimary
                    elide: Text.ElideRight
                }
                Text {
                    Layout.fillWidth: true
                    text: root.subtitle()
                    wrapMode: Text.Wrap
                    font.family: theme.fontFamily; font.pixelSize: theme.bodySize
                    color: root.updateState === "error" ? theme.danger : theme.textMuted
                }
            }
        }

        // Versões
        RowLayout {
            Layout.leftMargin: 22; Layout.rightMargin: 22; Layout.bottomMargin: 16
            visible: root.hasUpdate
            spacing: 8
            Rectangle {
                visible: root.currentVersion !== ""
                implicitWidth: currentLabel.implicitWidth + 18; implicitHeight: 24
                radius: 12; color: theme.controlBackground; border.color: theme.border
                Text { id: currentLabel; anchors.centerIn: parent; text: "v" + root.currentVersion
                    font.family: theme.fontFamily; font.pixelSize: theme.secondarySize; color: theme.textMuted }
            }
            Controls.DesignIcon {
                visible: root.currentVersion !== ""
                Layout.preferredWidth: 14; Layout.preferredHeight: 14; name: "right"; color: theme.textMuted
            }
            Rectangle {
                implicitWidth: newLabel.implicitWidth + 18; implicitHeight: 24
                radius: 12; color: theme.actionBackground
                Text { id: newLabel; anchors.centerIn: parent; text: "v" + root.newVersion
                    font.family: theme.fontFamily; font.pixelSize: theme.secondarySize; font.weight: Font.DemiBold
                    color: theme.actionForeground }
            }
        }

        // Novidades
        Rectangle {
            Layout.fillWidth: true
            Layout.leftMargin: 22; Layout.rightMargin: 22; Layout.bottomMargin: 16
            Layout.preferredHeight: Math.min(notesColumn.implicitHeight + 28, 240)
            visible: root.noteBlocks.length > 0
            radius: 10
            color: theme.controlBackground
            border.color: theme.border

            Flickable {
                id: notesFlick
                anchors.fill: parent
                anchors.margins: 14
                contentHeight: notesColumn.implicitHeight
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar {
                    policy: notesFlick.contentHeight > notesFlick.height ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff
                    width: 6
                    background: Item {}
                    contentItem: Rectangle { implicitWidth: 4; radius: 2; color: theme.controlBorder; opacity: 0.6 }
                }

                ColumnLayout {
                    id: notesColumn
                    width: notesFlick.width - 10
                    spacing: 8
                    Text {
                        visible: root.noteBlocks.length > 0 && root.noteBlocks[0].kind !== "heading"
                        text: "O QUE HÁ DE NOVO"
                        font.family: theme.fontFamily; font.pixelSize: theme.captionSize; font.weight: Font.DemiBold
                        font.letterSpacing: 0.8
                        color: theme.textMuted
                    }
                    Repeater {
                        model: root.noteBlocks
                        delegate: Item {
                            required property var modelData
                            required property int index
                            Layout.fillWidth: true
                            Layout.topMargin: modelData.kind === "heading" && index > 0 ? 6 : 0
                            implicitHeight: modelData.kind === "item" ? itemRow.implicitHeight : blockText.implicitHeight
                            Text {
                                id: blockText
                                visible: modelData.kind !== "item"
                                width: parent.width
                                text: modelData.kind === "heading" ? modelData.text.toUpperCase() : modelData.text
                                textFormat: Text.StyledText
                                wrapMode: Text.Wrap
                                font.family: theme.fontFamily
                                font.pixelSize: modelData.kind === "heading" ? theme.captionSize : theme.bodySize
                                font.weight: modelData.kind === "heading" ? Font.DemiBold : Font.Normal
                                font.letterSpacing: modelData.kind === "heading" ? 0.8 : 0
                                color: modelData.kind === "heading" ? theme.textMuted : theme.textSecondary
                            }
                            Row {
                                id: itemRow
                                visible: modelData.kind === "item"
                                width: parent.width
                                spacing: 10
                                Rectangle {
                                    y: 6; width: 6; height: 6; radius: 3
                                    color: theme.textPrimary
                                }
                                Text {
                                    width: parent.width - 16
                                    text: modelData.text
                                    textFormat: Text.StyledText
                                    wrapMode: Text.Wrap
                                    lineHeight: 1.15
                                    font.family: theme.fontFamily; font.pixelSize: theme.bodySize
                                    color: theme.textPrimary
                                }
                            }
                        }
                    }
                }
            }
        }

        // Progresso do download
        ColumnLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 22; Layout.rightMargin: 22; Layout.bottomMargin: 16
            visible: root.updateState === "downloading" || root.updateState === "verifying"
            spacing: 6
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 6; radius: 3
                color: theme.surfaceHover
                Rectangle {
                    width: parent.width * Math.max(0, Math.min(1, root.controller ? root.controller.progress : 0))
                    height: parent.height; radius: 3
                    color: theme.actionBackground
                    Behavior on width { NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }
                }
            }
            Text {
                Layout.alignment: Qt.AlignRight
                text: root.updateState === "verifying" ? "Verificando…"
                    : Math.round((root.controller ? root.controller.progress : 0) * 100) + "%"
                font.family: theme.fontFamily; font.pixelSize: theme.captionSize
                color: theme.textMuted
            }
        }

        Text {
            Layout.fillWidth: true
            Layout.leftMargin: 22; Layout.rightMargin: 22; Layout.bottomMargin: 12
            visible: root.exporting
            wrapMode: Text.Wrap
            text: "A instalação ficará disponível após o fim da exportação."
            font.family: theme.fontFamily; font.pixelSize: theme.bodySize
            color: theme.warning
        }

        CheckBox {
            Layout.leftMargin: 22; Layout.bottomMargin: 14
            id: autoBox
            objectName: "automaticUpdatesCheckBox"
            text: "Baixar automaticamente"
            enabled: root.controller && root.controller.available
            checked: root.controller ? root.controller.automaticDownloads : false
            onToggled: if (root.controller) root.controller.automaticDownloads = checked
            padding: 0
            indicator: Rectangle {
                x: autoBox.leftPadding; y: (autoBox.height - height) / 2
                width: 16; height: 16; radius: 4
                color: autoBox.checked ? theme.actionBackground : "transparent"
                border.color: autoBox.checked ? theme.actionBackground : theme.controlBorder
                Controls.DesignIcon {
                    anchors.centerIn: parent; width: 12; height: 12
                    visible: autoBox.checked; name: "check"; color: theme.actionForeground
                }
            }
            contentItem: Text {
                leftPadding: autoBox.indicator.width + 8
                text: autoBox.text
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideRight
                font.family: theme.fontFamily; font.pixelSize: theme.secondarySize
                color: theme.textMuted
            }
        }
        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: theme.border }

        // Rodapé
        RowLayout {
            Layout.fillWidth: true
            Layout.margins: 16
            Layout.leftMargin: 22; Layout.rightMargin: 22
            spacing: 8
            Item { Layout.fillWidth: true }
            Controls.DesignButton {
                objectName: "checkUpdatesButton"
                text: "Verificar"
                visible: !root.hasUpdate && !root.busy
                enabled: root.controller && root.controller.available
                    && ["checking", "downloading", "verifying", "preparing", "installing", "ready"].indexOf(root.updateState) < 0
                onClicked: root.controller.retry()
            }
            Controls.DesignButton {
                text: "Cancelar"
                visible: root.updateState === "checking" || root.updateState === "downloading"
                onClicked: root.controller.cancel()
            }
            Controls.DesignButton {
                objectName: "laterUpdateButton"
                text: root.hasUpdate ? "Depois" : "Fechar"
                onClicked: root.close()
            }
            Controls.DesignButton {
                objectName: "installUpdateButton"
                primary: true
                text: "Reiniciar e atualizar"
                visible: root.updateState === "ready"
                enabled: !root.exporting
                onClicked: { root.close(); root.installRequested() }
            }
        }
    }

    enter: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 160; easing.type: Easing.OutCubic }
            NumberAnimation { property: "scale"; from: 0.96; to: 1; duration: 180; easing.type: Easing.OutCubic }
        }
    }
    exit: Transition { NumberAnimation { property: "opacity"; from: 1; to: 0; duration: theme.popupDuration; easing.type: Easing.InCubic } }
}
