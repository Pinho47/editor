// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Window

Item {
    id: root
    property string name: "plus"
    property color color: "white"
    implicitWidth: 16
    implicitHeight: 16
    readonly property var paths: ({
        check: "M5 12L10 17L20 7",
        download: "M12 4V15M7 10L12 15L17 10M5 20H19",
        save: "M5 3H17L21 7V21H3V3ZM7 3V9H17V3M7 21V14H17V21",
        restore: "M4 5V11H10M4 11A8 8 0 1 1 5 18",
        moon: "M20 14A8 8 0 0 1 10 4A8 8 0 1 0 20 14Z",
        sun: "M12 7A5 5 0 1 0 12 17A5 5 0 1 0 12 7M12 1V3M12 21V23M1 12H3M21 12H23M4 4L6 6M18 18L20 20M4 20L6 18M18 6L20 4",
        chip: "M6 6H18V18H6ZM9 9H15V15H9ZM9 2V6M15 2V6M9 18V22M15 18V22M2 9H6M2 15H6M18 9H22M18 15H22",
        plus: "M12 5V19M5 12H19", minus: "M5 12H19",
        play: "M8 5L19 12L8 19Z", pause: "M8 5V19M16 5V19",
        first: "M5 5V19M18 5L8 12L18 19Z", previous: "M16 5L6 12L16 19Z",
        next: "M8 5L18 12L8 19Z", last: "M19 5V19M6 5L16 12L6 19Z",
        volume: "M4 9H8L13 5V19L8 15H4ZM17 8Q22 12 17 16",
        muted: "M4 9H8L13 5V19L8 15H4ZM17 9L22 15M22 9L17 15",
        undo: "M9 5L4 10L9 15M4 10H14Q21 10 20 18",
        redo: "M15 5L20 10L15 15M20 10H10Q3 10 4 18",
        more: "M5 11V13M12 11V13M19 11V13", close: "M6 6L18 18M18 6L6 18",
        maximize: "M5 5H19V19H5Z", down: "M6 9L12 15L18 9", right: "M9 6L15 12L9 18",
        select: "M6 3L19 13L13 14L10 21Z", razor: "M6 4H18V20H6ZM9 8H15M9 16H15M12 8V16",
        split: "M12 3V21M4 7H9M15 7H20M4 17H9M15 17H20",
        text: "M4 5H20M12 5V20M8 20H16", delete: "M4 6H20M9 6V3H15V6M6 6L7 21H17L18 6M10 10V17M14 10V17",
        fit: "M8 4H4V8M16 4H20V8M4 16V20H8M20 16V20H16",
        timelineFit: "M4 4H20V20H4ZM7 9H10M12 9H17M7 13H15M7 17H17",
        video: "M3 5H21V19H3ZM3 9H21M3 15H21M8 5V9M16 5V9M8 15V19M16 15V19",
        audio: "M5 10V15M10 5V20M15 8V17M20 11V14",
        folder: "M3 7H10L12 10H21V20H3ZM3 7V4H10L12 7H19V10",
        inspector: "M6 3V21M18 3V21M3 8H9M15 16H21",
        lock: "M7 10V7Q7 2 12 2Q17 2 17 7V10M5 10H19V21H5Z",
        lockOpen: "M9 10V6Q9 2 13 2Q17 2 17 5V6M5 10H19V21H5Z"
    })
    Image {
        anchors.fill: parent
        visible: root.name !== ""
        sourceSize.width: Math.ceil(width * Screen.devicePixelRatio * 2)
        sourceSize.height: Math.ceil(height * Screen.devicePixelRatio * 2)
        smooth: true
        mipmap: true
        source: root.name !== "" ? ("data:image/svg+xml," + encodeURIComponent(
            '<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24">'
            + '<path d="' + (root.paths[root.name] || root.paths.plus)
            + '" fill="' + (root.name === "play" ? root.color : "none")
            + '" stroke="' + root.color + '" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round"/></svg>')) : ""
    }
}
