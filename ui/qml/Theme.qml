// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

pragma Singleton
import QtQuick

QtObject {
    readonly property int motionDuration: 120
    readonly property int popupDuration: 100
    property bool animationsEnabled: false
    function enableAnimations() { animationsEnabled = true }
    onIsLightChanged: {
        animationsEnabled = false
        Qt.callLater(enableAnimations)
    }
    Component.onCompleted: Qt.callLater(enableAnimations)
    readonly property bool isLight: projectVm ? projectVm.themeMode === "light" : false
    readonly property string fontFamily: "Inter"
    readonly property string monoFamily: "Consolas"
    readonly property int bodySize: 12
    readonly property int secondarySize: 11
    readonly property int captionSize: 10
    readonly property int titleSize: 13
    readonly property int controlHeight: 28
    readonly property int smallRadius: 6
    readonly property int panelHeaderHeight: 32
    readonly property int panelRadius: 8
    readonly property int spacing: 8
    readonly property int panelPadding: 16
    readonly property color appBackground: isLight ? "#F2F2F2" : "#121212"
    readonly property color panelBackground: isLight ? "#FFFFFF" : "#1B1B1B"
    readonly property color panelHeader: isLight ? "#F8F8F8" : "#202020"
    readonly property color previewBackground: "#0B0B0B"
    readonly property color previewForeground: "#F2F2F2"
    readonly property color controlBackground: isLight ? "#F5F5F5" : "#262626"
    readonly property color surfaceHover: isLight ? "#EAEAEA" : "#333333"
    readonly property color border: isLight ? "#DEDEDE" : "#363636"
    readonly property color borderStrong: "#777777"
    readonly property color controlBorder: isLight ? "#868686" : "#777777"
    readonly property color textPrimary: isLight ? "#171717" : "#F2F2F2"
    readonly property color textSecondary: isLight ? "#444444" : "#CCCCCC"
    readonly property color textMuted: isLight ? "#5C5C5C" : "#B0B0B0"
    readonly property color actionBackground: isLight ? "#171717" : "#F2F2F2"
    readonly property color actionForeground: isLight ? "#FFFFFF" : "#151515"
    readonly property color actionHover: isLight ? "#303030" : "#FFFFFF"
    readonly property color actionPressed: isLight ? "#000000" : "#D9D9D9"
    readonly property color selectedSurface: isLight ? "#E6E6E6" : "#333333"
    readonly property color selectedBorder: isLight ? "#666666" : "#8A8A8A"
    readonly property color focusColor: isLight ? "#171717" : "#FFFFFF"
    readonly property color accent: actionBackground
    readonly property color accentHover: actionHover
    readonly property color accentSoft: selectedSurface
    readonly property color warning: isLight ? "#805400" : "#E4BC78"
    readonly property color danger: isLight ? "#AA2730" : "#F48C94"
    readonly property color dangerSoft: isLight ? "#FBE9EB" : "#392024"
    readonly property color previewSelection: "#64B5FF"
    readonly property color previewHandle: "#FFFFFF"
    readonly property color previewHandleBorder: "#2389DF"
    readonly property color previewOverlay: "#202020"
    readonly property color previewOverlayBorder: "#606060"
    readonly property color previewMuted: "#B0B0B0"
    readonly property color preparedRam: "#55A5E8"
    readonly property color preparedDisk: "#50B878"
}
