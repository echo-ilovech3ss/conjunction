import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Shapes
import Conjunction.Design

ApplicationWindow {
    id: win
    visible: true
    width: (typeof initialWidth !== "undefined" && initialWidth > 0) ? initialWidth : 1120
    height: (typeof initialHeight !== "undefined" && initialHeight > 0) ? initialHeight : 700
    minimumWidth: 820
    minimumHeight: 540
    title: "Software"
    color: "transparent"

    property var pendingRemoval: null

    readonly property bool dark: SoftwareBackend.isDark
    readonly property color cardBg: dark ? Qt.rgba(1, 1, 1, 0.065) : Qt.rgba(1, 1, 1, 0.78)
    readonly property color cardHover: dark ? Qt.rgba(1, 1, 1, 0.115) : Qt.rgba(1, 1, 1, 0.94)
    readonly property color rimCol: dark ? Qt.rgba(1, 1, 1, 0.13) : Qt.rgba(0, 0, 0, 0.09)
    readonly property color rimBright: dark ? Qt.rgba(1, 1, 1, 0.25) : Qt.rgba(1, 1, 1, 0.96)
    readonly property color textPrimary: dark ? "#F5F7FC" : "#141924"
    readonly property color textMuted: dark ? "#9AA6BC" : "#535F73"
    readonly property color accent: "#0A84FF"
    readonly property color okCol: "#30D158"
    readonly property color warnCol: "#FF9F0A"
    readonly property color errCol: "#FF453A"

    readonly property var categoryItems: [
        { id: "web", label: "Browse the web", glyph: "globe" },
        { id: "chat", label: "Chat & calls", glyph: "chat" },
        { id: "media", label: "Music & video", glyph: "play" },
        { id: "work", label: "Work & school", glyph: "work" },
        { id: "games", label: "Games", glyph: "games" },
        { id: "creative", label: "Photos & art", glyph: "photo" },
        { id: "tools", label: "Everyday tools", glyph: "tools" }
    ]

    // Pure vector SVG paths so icons render crisply even without optional icon fonts
    readonly property var glyphPaths: ({
        "home": "M12 3l9 8h-3v9h-5v-6h-2v6H6v-9H3l9-8z",
        "grid": "M4 4h7v7H4V4zm9 0h7v7h-7V4zM4 13h7v7H4v-7zm9 0h7v7h-7v-7z",
        "download": "M12 3v10.17l3.59-3.58L17 11l-5 5-5-5 1.41-1.41L11 13.17V3h2zM5 18h14v2H5v-2z",
        "globe": "M12 2a10 10 0 1 0 0 20 10 10 0 0 0 0-20zm6.93 9h-3.02a15.3 15.3 0 0 0-1.38-5.01A8.03 8.03 0 0 1 18.93 11zM12 4.04c.83 1.2 1.48 2.53 1.91 3.96h-3.82c.43-1.43 1.08-2.76 1.91-3.96zM4.26 14C4.1 13.36 4 12.69 4 12s.1-1.36.26-2h3.38c-.08.66-.14 1.32-.14 2s.06 1.34.14 2H4.26zm.82 2h2.95c.32 1.25.78 2.45 1.38 3.56A7.987 7.987 0 0 1 5.08 16zm2.95-8H5.08a7.987 7.987 0 0 1 4.33-3.56A15.65 15.65 0 0 0 8.03 8zM12 19.96c-.83-1.2-1.48-2.53-1.91-3.96h3.82c-.43 1.43-1.08 2.76-1.91 3.96zM14.34 14H9.66c-.09-.66-.16-1.32-.16-2s.07-1.35.16-2h4.68c.09.65.16 1.32.16 2s-.07 1.34-.16 2zm.25 5.56c.6-1.11 1.06-2.31 1.38-3.56h2.95a8.03 8.03 0 0 1-4.33 3.56zM16.36 14c.08-.66.14-1.32.14-2s-.06-1.34-.14-2h3.38c.16.64.26 1.31.26 2s-.1 1.36-.26 2h-3.38z",
        "chat": "M4 4h16a2 2 0 0 1 2 2v10a2 2 0 0 1-2 2H8l-4 4V6a2 2 0 0 1 2-2zm2 4v2h12V8H6zm0 4v2h8v-2H6z",
        "play": "M12 2a10 10 0 1 0 0 20 10 10 0 0 0 0-20zm-2 14.5v-9l6 4.5-6 4.5z",
        "work": "M10 4h4a2 2 0 0 1 2 2v2h4a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2H4a2 2 0 0 1-2-2v-8a2 2 0 0 1 2-2h4V6a2 2 0 0 1 2-2zm4 4V6h-4v2h4z",
        "games": "M6 8h12a4 4 0 0 1 4 4v3a3 3 0 0 1-5.12 2.12L15.76 16H8.24l-1.12 1.12A3 3 0 0 1 2 15v-3a4 4 0 0 1 4-4zm1 3v2H5v2h2v2h2v-2h2v-2H9v-2H7zm9 1a1.25 1.25 0 1 0 0 2.5A1.25 1.25 0 0 0 16 12zm2.5 2a1.25 1.25 0 1 0 0 2.5 1.25 1.25 0 0 0 0-2.5z",
        "photo": "M4 4h16a2 2 0 0 1 2 2v12a2 2 0 0 1-2 2H4a2 2 0 0 1-2-2V6a2 2 0 0 1 2-2zm1.5 12h13l-4.2-5.4-3.1 3.9-2.2-2.7L5.5 16zM8.5 9.5a1.5 1.5 0 1 0 0-3 1.5 1.5 0 0 0 0 3z",
        "tools": "M14.7 6.3a1 1 0 0 0 0 1.4l1.6 1.6a1 1 0 0 0 1.4 0l3.77-3.77a6 6 0 0 1-7.94 7.94l-6.91 6.91a2.12 2.12 0 0 1-3-3l6.91-6.91a6 6 0 0 1 7.94-7.94l-3.76 3.76z",
        "settings": "M19.14 12.94c.04-.3.06-.61.06-.94s-.02-.64-.07-.94l2.03-1.58a.5.5 0 0 0 .12-.61l-1.92-3.32a.5.5 0 0 0-.59-.22l-2.39.96a7.1 7.1 0 0 0-1.62-.94l-.36-2.54a.5.5 0 0 0-.48-.41h-3.84a.5.5 0 0 0-.47.41l-.36 2.54a7.1 7.1 0 0 0-1.62.94l-2.39-.96a.5.5 0 0 0-.59.22L2.74 8.87a.5.5 0 0 0 .12.61l2.03 1.58c-.05.3-.09.63-.09.94s.02.64.07.94l-2.03 1.58a.5.5 0 0 0-.12.61l1.92 3.32c.12.22.37.29.59.22l2.39-.96c.5.38 1.03.7 1.62.94l.36 2.54c.05.24.24.41.48.41h3.84c.24 0 .44-.17.47-.41l.36-2.54c.59-.24 1.13-.56 1.62-.94l2.39.96c.22.08.47 0 .59-.22l1.92-3.32a.5.5 0 0 0-.12-.61l-2.01-1.58zM12 15.6A3.6 3.6 0 1 1 12 8.4a3.6 3.6 0 0 1 0 7.2z",
        "search": "M15.5 14h-.79l-.28-.27A6.47 6.47 0 0 0 16 9.5 6.5 6.5 0 1 0 9.5 16c1.61 0 3.09-.59 4.23-1.57l.27.28v.79l5 4.99L20.49 19l-4.99-5zm-6 0C7.01 14 5 11.99 5 9.5S7.01 5 9.5 5 14 7.01 14 9.5 11.99 14 9.5 14z",
        "refresh": "M17.65 6.35A7.96 7.96 0 0 0 12 4a8 8 0 1 0 7.73 10h-2.08A6 6 0 1 1 12 6c1.66 0 3.14.69 4.22 1.78L13 11h7V4l-2.35 2.35z",
        "back": "M15.41 7.41L14 6l-6 6 6 6 1.41-1.41L10.83 12z",
        "check": "M9 16.17L4.83 12l-1.42 1.41L9 19 21 7l-1.41-1.41z"
    })

    // Crisp vector icon component
    component NavGlyph: Item {
        property string name: ""
        property int size: 15
        property color color: win.textMuted
        width: size
        height: size
        implicitWidth: size
        implicitHeight: size
        Shape {
            anchors.fill: parent
            ShapePath {
                fillColor: color
                strokeColor: "transparent"
                strokeWidth: 0
                scale: Qt.size(size / 24.0, size / 24.0)
                PathSvg { path: win.glyphPaths[name] || "" }
            }
        }
    }

    // Bulletproof anchored app card (never collapses text behind buttons)
    component AppCard: Rectangle {
        id: card
        property var app: ({})
        property bool allowSystem: false
        readonly property var job: win.appJob(app.id || "")
        readonly property bool isRunning: job !== null && job.running === true
        readonly property bool isSystem: app.provider !== undefined && app.provider !== "" && app.provider !== "flatpak"
        readonly property bool isInstalled: app.installed === true || SoftwareBackend.isAppInstalled(app.id || "") || (job !== null && job.phase === "committed")

        height: 82
        radius: 14
        color: cardHover.hovered ? win.cardHover : win.cardBg
        border.color: cardHover.hovered ? win.rimBright : win.rimCol
        border.width: 1

        HoverHandler { id: cardHover }
        TapHandler {
            onTapped: {
                if (!card.isSystem) SoftwareBackend.openAppDetailsMap(card.app)
            }
        }

        Image {
            id: cardIcon
            anchors.left: parent.left
            anchors.leftMargin: 13
            anchors.verticalCenter: parent.verticalCenter
            width: 48
            height: 48
            source: win.iconUrl(card.app.icon, card.app.id, card.app.name)
            sourceSize: Qt.size(96, 96)
            fillMode: Image.PreserveAspectFit
            smooth: true
            mipmap: true
        }

        // Action pill anchored strictly to the right edge
        Rectangle {
            id: pillBtn
            visible: !card.isSystem || card.app.provider === "homebrew"
            anchors.right: parent.right
            anchors.rightMargin: 13
            anchors.verticalCenter: parent.verticalCenter
            width: card.isRunning ? 70 : 62
            height: 30
            radius: 15
            clip: true
            color: card.isSystem
                   ? (win.dark ? Qt.rgba(1, 1, 1, 0.12) : Qt.rgba(0, 0, 0, 0.08))
                   : (card.isInstalled
                      ? (win.dark ? Qt.rgba(1, 1, 1, 0.14) : Qt.rgba(0, 0, 0, 0.08))
                      : (card.isRunning ? Qt.rgba(0.04, 0.52, 1.0, 0.22) : win.accent))
            border.color: (card.isInstalled || card.isSystem) ? win.rimCol : "transparent"

            Rectangle {
                visible: card.isRunning
                anchors.left: parent.left
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                width: parent.width * Math.max(0.10, (card.job ? card.job.progress : 0) / 100.0)
                color: win.accent
                radius: 15
            }

            Text {
                anchors.centerIn: parent
                text: card.isSystem ? "Copy"
                      : (card.isRunning ? ((card.job ? card.job.progress : 0) + "%")
                      : (card.isInstalled ? "Open" : "Get"))
                font.pixelSize: 12
                font.bold: true
                color: card.isSystem ? win.textPrimary : (card.isInstalled ? win.accent : "#FFFFFF")
            }

            TapHandler {
                onTapped: {
                    if (card.isSystem) SoftwareBackend.copyCliCommand(card.app.id)
                    else if (card.isRunning) SoftwareBackend.cancelJob(card.job.job_id)
                    else if (card.isInstalled) SoftwareBackend.launchApp(card.app.id)
                    else SoftwareBackend.installOffer("flatpak", card.app.id, card.app.name)
                }
            }
        }

        // Text column strictly bounded between icon and pill button
        Column {
            anchors.left: cardIcon.right
            anchors.leftMargin: 12
            anchors.right: pillBtn.visible ? pillBtn.left : parent.right
            anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            spacing: 3

            Row {
                width: parent.width
                spacing: 5
                Text {
                    id: cardTitle
                    width: Math.min(implicitWidth, parent.width - (verDot.visible ? 18 : 0) - (sysTag.visible ? sysTag.width + 6 : 0))
                    text: card.app.name || ""
                    font.pixelSize: 14
                    font.bold: true
                    color: win.textPrimary
                    elide: Text.ElideRight
                }
                Rectangle {
                    id: verDot
                    visible: !card.isSystem && card.app.verified === true
                    width: 14; height: 14; radius: 7
                    color: Qt.rgba(0.04, 0.52, 1.0, 0.18)
                    anchors.verticalCenter: parent.verticalCenter
                    NavGlyph { anchors.centerIn: parent; name: "check"; size: 10; color: win.accent }
                }
                Rectangle {
                    id: sysTag
                    visible: card.isSystem && SoftwareBackend.advancedMode
                    width: sysTagLbl.implicitWidth + 8
                    height: 16
                    radius: 4
                    color: Qt.rgba(1, 0.62, 0.04, 0.22)
                    anchors.verticalCenter: parent.verticalCenter
                    Text {
                        id: sysTagLbl
                        anchors.centerIn: parent
                        text: card.app.provider || ""
                        font.pixelSize: 9
                        font.bold: true
                        color: win.warnCol
                    }
                }
            }

            Text {
                width: parent.width
                text: card.app.summary || card.app.developer || ""
                font.pixelSize: 11
                color: win.textMuted
                elide: Text.ElideRight
                maximumLineCount: 2
                wrapMode: Text.WordWrap
            }
        }
    }

    function iconUrl(iconRef, id, name) {
        var cands = []
        function add(v) {
            if (!v) return
            var parts = String(v).split(",")
            for (var i = 0; i < parts.length; ++i) {
                var s = parts[i].trim()
                if (s && cands.indexOf(s) === -1) cands.push(s)
            }
        }
        add(iconRef)
        add(id)
        var lbl = name || id || "App"
        return "image://icon/" + encodeURIComponent(cands.join(",")) + "?label=" + encodeURIComponent(lbl)
    }

    function fmtSize(bytes) {
        if (!bytes || bytes <= 0) return ""
        if (bytes >= 1073741824) return (bytes / 1073741824).toFixed(1) + " GB"
        if (bytes >= 1048576) return Math.round(bytes / 1048576) + " MB"
        if (bytes >= 1024) return Math.round(bytes / 1024) + " KB"
        return bytes + " B"
    }

    function appJob(appId) {
        return SoftwareBackend.jobByApp[appId] || null
    }

    function hasDetails() {
        return SoftwareBackend.selectedApp && SoftwareBackend.selectedApp.id !== undefined && SoftwareBackend.selectedApp.id !== ""
    }

    Shortcut {
        sequence: "Ctrl+F"
        onActivated: searchInput.forceActiveFocus()
    }
    Shortcut {
        sequence: "Escape"
        onActivated: {
            if (win.pendingRemoval) win.pendingRemoval = null
            else if (win.hasDetails()) SoftwareBackend.closeAppDetails()
        }
    }

    // Cosmic translucent backdrop
    Item {
        id: bgLayer
        anchors.fill: parent
        Rectangle {
            anchors.fill: parent
            gradient: Gradient {
                orientation: Gradient.Vertical
                GradientStop { position: 0.0; color: win.dark ? "#0B1630" : "#EEF4FC" }
                GradientStop { position: 0.55; color: win.dark ? "#111B33" : "#E1EAF6" }
                GradientStop { position: 1.0; color: win.dark ? "#0D111F" : "#D6E3F2" }
            }
        }
        Canvas {
            anchors.fill: parent
            onPaint: {
                var ctx = getContext("2d")
                ctx.clearRect(0, 0, width, height)
                var g1 = ctx.createRadialGradient(width * 0.12, height * 0.12, 0, width * 0.12, height * 0.12, width * 0.36)
                g1.addColorStop(0.0, win.dark ? "rgba(0, 175, 255, 0.24)" : "rgba(0, 175, 255, 0.18)")
                g1.addColorStop(1.0, "rgba(0, 175, 255, 0.0)")
                ctx.fillStyle = g1
                ctx.fillRect(0, 0, width, height)

                var g2 = ctx.createRadialGradient(width * 0.88, height * 0.84, 0, width * 0.88, height * 0.84, width * 0.34)
                g2.addColorStop(0.0, win.dark ? "rgba(155, 92, 255, 0.20)" : "rgba(155, 92, 255, 0.16)")
                g2.addColorStop(1.0, "rgba(155, 92, 255, 0.0)")
                ctx.fillStyle = g2
                ctx.fillRect(0, 0, width, height)
            }
            onWidthChanged: requestPaint()
            onHeightChanged: requestPaint()
        }
    }

    RowLayout {
        anchors.fill: parent
        spacing: 0

        // Floating Liquid Glass Sidebar
        Item {
            Layout.preferredWidth: 224
            Layout.fillHeight: true
            Layout.margins: 12
            Layout.rightMargin: 0

            GlassSurface {
                anchors.fill: parent
                cornerRadius: 16
                variant: "regular"
                darkMode: win.dark
                backdropItem: bgLayer
                shadowPreset: "pill"
            }

            // Clean translucent backing so sidebar reads crisply even under software rendering
            Rectangle {
                anchors.fill: parent
                radius: 16
                color: win.dark ? Qt.rgba(1, 1, 1, 0.045) : Qt.rgba(1, 1, 1, 0.55)
                border.color: win.rimCol
            }

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 12
                spacing: 4

                // Brand header
                RowLayout {
                    spacing: 10
                    Layout.leftMargin: 6
                    Layout.topMargin: 4
                    Layout.bottomMargin: 8
                    Rectangle {
                        width: 28; height: 28; radius: 7
                        gradient: Gradient {
                            GradientStop { position: 0.0; color: "#2FA8FF" }
                            GradientStop { position: 1.0; color: "#0060DF" }
                        }
                        NavGlyph { anchors.centerIn: parent; name: "download"; size: 16; color: "#FFFFFF" }
                    }
                    Label {
                        text: "Software"
                        font.pixelSize: 19
                        font.bold: true
                        color: win.textPrimary
                    }
                }

                // Primary nav
                Repeater {
                    model: [
                        { id: "discover", label: "Discover", glyph: "home" },
                        { id: "installed", label: "Installed", glyph: "grid" },
                        { id: "updates", label: "Updates", glyph: "download" }
                    ]
                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 34
                        radius: 9
                        property bool active: !win.hasDetails() && SoftwareBackend.activeTab === modelData.id
                        color: active ? win.accent : (navHover.hovered ? win.cardHover : "transparent")
                        HoverHandler { id: navHover }
                        TapHandler {
                            onTapped: {
                                SoftwareBackend.searchQuery = ""
                                SoftwareBackend.activeTab = modelData.id
                            }
                        }
                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 10
                            spacing: 9
                            NavGlyph { name: modelData.glyph; size: 15; color: parent.parent.active ? "#FFFFFF" : win.textMuted }
                            Label {
                                Layout.fillWidth: true
                                text: modelData.label
                                color: parent.parent.active ? "#FFFFFF" : win.textPrimary
                                font.pixelSize: 13
                                font.weight: parent.parent.active ? Font.DemiBold : Font.Normal
                                elide: Text.ElideRight
                            }
                            Rectangle {
                                visible: modelData.id === "updates" && SoftwareBackend.updateCount > 0
                                radius: 9
                                implicitWidth: Math.max(18, badgeNum.implicitWidth + 8)
                                height: 18
                                color: parent.parent.active ? Qt.rgba(1, 1, 1, 0.28) : win.accent
                                Label {
                                    id: badgeNum
                                    anchors.centerIn: parent
                                    text: String(SoftwareBackend.updateCount)
                                    color: "#FFFFFF"
                                    font.pixelSize: 10
                                    font.bold: true
                                }
                            }
                        }
                    }
                }

                // Categories section
                Label {
                    text: "Categories"
                    font.pixelSize: 11
                    font.weight: Font.DemiBold
                    color: win.textMuted
                    Layout.leftMargin: 10
                    Layout.topMargin: 12
                    Layout.bottomMargin: 2
                }

                Repeater {
                    model: win.categoryItems
                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 30
                        radius: 8
                        property bool active: !win.hasDetails() && SoftwareBackend.activeTab === "group" && SoftwareBackend.activeGroup === modelData.id
                        color: active ? win.accent : (catHover.hovered ? win.cardHover : "transparent")
                        HoverHandler { id: catHover }
                        TapHandler {
                            onTapped: {
                                SoftwareBackend.searchQuery = ""
                                SoftwareBackend.activeGroup = modelData.id
                            }
                        }
                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 10
                            spacing: 9
                            NavGlyph { name: modelData.glyph; size: 14; color: parent.parent.active ? "#FFFFFF" : win.textMuted }
                            Label {
                                Layout.fillWidth: true
                                text: modelData.label
                                color: parent.parent.active ? "#FFFFFF" : win.textPrimary
                                font.pixelSize: 12
                                font.weight: parent.parent.active ? Font.DemiBold : Font.Normal
                                elide: Text.ElideRight
                            }
                        }
                    }
                }

                // Advanced-only System & Sources tab
                Rectangle {
                    visible: SoftwareBackend.advancedMode
                    Layout.fillWidth: true
                    Layout.preferredHeight: 32
                    Layout.topMargin: 8
                    radius: 8
                    property bool active: !win.hasDetails() && SoftwareBackend.activeTab === "sources"
                    color: active ? win.accent : (srcHover.hovered ? win.cardHover : "transparent")
                    HoverHandler { id: srcHover }
                    TapHandler { onTapped: SoftwareBackend.activeTab = "sources" }
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        spacing: 9
                        NavGlyph { name: "settings"; size: 14; color: parent.parent.active ? "#FFFFFF" : win.textMuted }
                        Label {
                            Layout.fillWidth: true
                            text: "Sources & System"
                            color: parent.parent.active ? "#FFFFFF" : win.textPrimary
                            font.pixelSize: 12
                            elide: Text.ElideRight
                        }
                    }
                }

                Item { Layout.fillHeight: true }

                // Sleek pill Advanced toggle
                Rectangle {
                    Layout.fillWidth: true
                    height: 36
                    radius: 10
                    color: win.cardBg
                    border.color: win.rimCol
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 11
                        anchors.rightMargin: 10
                        Label {
                            Layout.fillWidth: true
                            text: "Advanced"
                            font.pixelSize: 12
                            color: win.textMuted
                        }
                        Rectangle {
                            width: 34; height: 19; radius: 9.5
                            color: SoftwareBackend.advancedMode ? win.accent : (win.dark ? Qt.rgba(1, 1, 1, 0.20) : Qt.rgba(0, 0, 0, 0.16))
                            Behavior on color { ColorAnimation { duration: 140 } }
                            Rectangle {
                                width: 15; height: 15; radius: 7.5
                                anchors.verticalCenter: parent.verticalCenter
                                x: SoftwareBackend.advancedMode ? 17 : 2
                                color: "#FFFFFF"
                                Behavior on x { NumberAnimation { duration: 140 } }
                            }
                            TapHandler { onTapped: SoftwareBackend.advancedMode = !SoftwareBackend.advancedMode }
                        }
                    }
                }
            }
        }

        // Main Content Pane
        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 12

            // Top bar: Search + Refresh pill
            RowLayout {
                Layout.fillWidth: true
                Layout.leftMargin: 18
                Layout.rightMargin: 18
                Layout.topMargin: 14
                spacing: 10

                // Back button when viewing details
                Rectangle {
                    visible: win.hasDetails()
                    Layout.preferredHeight: 38
                    Layout.preferredWidth: 80
                    radius: 10
                    color: backHover.hovered ? win.cardHover : win.cardBg
                    border.color: win.rimCol
                    HoverHandler { id: backHover }
                    TapHandler { onTapped: SoftwareBackend.closeAppDetails() }
                    RowLayout {
                        anchors.centerIn: parent
                        spacing: 4
                        NavGlyph { name: "back"; size: 16; color: win.textPrimary }
                        Label { text: "Back"; font.pixelSize: 13; font.weight: Font.Medium; color: win.textPrimary }
                    }
                }

                // Search field
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 38
                    radius: 10
                    color: win.cardBg
                    border.color: searchInput.activeFocus ? win.accent : win.rimCol
                    border.width: 1
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 12
                        anchors.rightMargin: 8
                        spacing: 8
                        NavGlyph { name: "search"; size: 16; color: win.textMuted }
                        TextField {
                            id: searchInput
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            placeholderText: "Search apps, games, and tools…"
                            text: SoftwareBackend.searchQuery
                            onTextChanged: SoftwareBackend.searchQuery = text
                            color: win.textPrimary
                            placeholderTextColor: win.textMuted
                            background: Item {}
                            font.pixelSize: 13
                            verticalAlignment: TextInput.AlignVCenter
                        }
                        Rectangle {
                            visible: searchInput.text.length > 0
                            width: 22; height: 22; radius: 11
                            color: clrHover.hovered ? win.cardHover : "transparent"
                            HoverHandler { id: clrHover }
                            TapHandler { onTapped: searchInput.text = "" }
                            Label { anchors.centerIn: parent; text: "×"; font.pixelSize: 15; color: win.textMuted }
                        }
                    }
                }

                // Refresh pill
                Rectangle {
                    Layout.preferredHeight: 38
                    Layout.preferredWidth: refRow.implicitWidth + 24
                    radius: 10
                    color: refHover.hovered && !SoftwareBackend.refreshing ? win.cardHover : win.cardBg
                    border.color: win.rimCol
                    HoverHandler { id: refHover }
                    TapHandler {
                        enabled: !SoftwareBackend.refreshing
                        onTapped: SoftwareBackend.rebuildLocalCatalog()
                    }
                    RowLayout {
                        id: refRow
                        anchors.centerIn: parent
                        spacing: 7
                        NavGlyph {
                            name: "refresh"
                            size: 14
                            color: SoftwareBackend.refreshing ? win.accent : win.textPrimary
                            RotationAnimator on rotation {
                                running: SoftwareBackend.refreshing
                                from: 0; to: 360; duration: 1000
                                loops: Animation.Infinite
                            }
                        }
                        Label {
                            text: SoftwareBackend.refreshing ? "Loading…" : "Refresh"
                            font.pixelSize: 12
                            font.weight: Font.Medium
                            color: win.textPrimary
                        }
                    }
                }
            }

            // Friendly loading / offline / status banner
            Rectangle {
                Layout.fillWidth: true
                Layout.leftMargin: 18
                Layout.rightMargin: 18
                visible: SoftwareBackend.refreshing || SoftwareBackend.lastError.length > 0 || SoftwareBackend.lastMessage.length > 0
                implicitHeight: bannerRow.implicitHeight + 16
                radius: 11
                color: SoftwareBackend.lastError.length > 0
                       ? (win.dark ? "#2EFF453A" : "#1AFF3B30")
                       : (SoftwareBackend.refreshing ? (win.dark ? "#240A84FF" : "#140A84FF") : (win.dark ? "#2430D158" : "#1630D158"))
                border.color: SoftwareBackend.lastError.length > 0
                              ? win.errCol
                              : (SoftwareBackend.refreshing ? win.accent : win.okCol)
                border.width: 1

                RowLayout {
                    id: bannerRow
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    anchors.rightMargin: 10
                    anchors.topMargin: 8
                    anchors.bottomMargin: 8
                    spacing: 10

                    NavGlyph {
                        visible: SoftwareBackend.refreshing && SoftwareBackend.lastError.length === 0
                        name: "refresh"
                        size: 14
                        color: win.accent
                        RotationAnimator on rotation {
                            running: SoftwareBackend.refreshing && SoftwareBackend.lastError.length === 0
                            from: 0; to: 360; duration: 1000
                            loops: Animation.Infinite
                        }
                    }

                    Label {
                        Layout.fillWidth: true
                        text: {
                            if (SoftwareBackend.lastError.length > 0) return SoftwareBackend.lastError
                            if (SoftwareBackend.refreshing) return "Getting the latest app list and icons from the catalog…"
                            return SoftwareBackend.lastMessage
                        }
                        color: SoftwareBackend.lastError.length > 0 ? (win.dark ? "#FF8A82" : "#B31910") : win.textPrimary
                        font.pixelSize: 12
                        wrapMode: Text.WordWrap
                    }

                    Rectangle {
                        visible: SoftwareBackend.offline || SoftwareBackend.lastError.length > 0
                        Layout.preferredHeight: 28
                        Layout.preferredWidth: tryLbl.implicitWidth + 20
                        radius: 7
                        color: win.accent
                        Label { id: tryLbl; anchors.centerIn: parent; text: "Try Again"; color: "#FFFFFF"; font.pixelSize: 11; font.bold: true }
                        TapHandler {
                            onTapped: {
                                SoftwareBackend.clearBanner()
                                SoftwareBackend.rebuildLocalCatalog()
                            }
                        }
                    }

                    Rectangle {
                        visible: !SoftwareBackend.refreshing && SoftwareBackend.lastError.length === 0 && SoftwareBackend.lastMessage.length > 0
                        width: 22; height: 22; radius: 11
                        color: "transparent"
                        Label { anchors.centerIn: parent; text: "×"; color: win.textMuted }
                        TapHandler { onTapped: SoftwareBackend.clearBanner() }
                    }
                }
            }

            // Stacked main area
            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true

                // ---------------------------------------------------------
                // 1. DISCOVER (Home grouped cards)
                // ---------------------------------------------------------
                ScrollView {
                    anchors.fill: parent
                    anchors.leftMargin: 18
                    anchors.rightMargin: 18
                    anchors.bottomMargin: 14
                    visible: !win.hasDetails() && SoftwareBackend.activeTab === "discover"
                    clip: true
                    contentWidth: availableWidth

                    ColumnLayout {
                        width: parent.width
                        spacing: 22

                        // Hero banner
                        Rectangle {
                            Layout.fillWidth: true
                            implicitHeight: heroInner.implicitHeight + 36
                            radius: 16
                            gradient: Gradient {
                                orientation: Gradient.Horizontal
                                GradientStop { position: 0.0; color: win.dark ? "#2C0A84FF" : "#220A84FF" }
                                GradientStop { position: 1.0; color: win.dark ? "#247C5CFF" : "#1A7C5CFF" }
                            }
                            border.color: win.rimBright
                            border.width: 1

                            RowLayout {
                                id: heroInner
                                anchors.fill: parent
                                anchors.margins: 18
                                spacing: 18

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 4
                                    Label {
                                        text: "Popular apps, ready in one click"
                                        font.pixelSize: 22
                                        font.bold: true
                                        color: win.textPrimary
                                        elide: Text.ElideRight
                                        Layout.fillWidth: true
                                    }
                                    Label {
                                        text: SoftwareBackend.isLive
                                              ? "Browsers, chat, music, work, games and creative apps — all checked and safe for this computer."
                                              : "Start with hand-picked favorites below while we finish loading the full catalog."
                                        font.pixelSize: 13
                                        color: win.textMuted
                                        wrapMode: Text.WordWrap
                                        Layout.fillWidth: true
                                    }
                                }

                                Row {
                                    spacing: 8
                                    Repeater {
                                        model: [
                                            { id: "org.mozilla.firefox", name: "Firefox" },
                                            { id: "com.spotify.Client", name: "Spotify" },
                                            { id: "com.discordapp.Discord", name: "Discord" },
                                            { id: "org.libreoffice.LibreOffice", name: "LibreOffice" }
                                        ]
                                        Image {
                                            width: 44; height: 44
                                            source: win.iconUrl(modelData.id, modelData.id, modelData.name)
                                            sourceSize: Qt.size(88, 88)
                                            fillMode: Image.PreserveAspectFit
                                            smooth: true
                                        }
                                    }
                                }
                            }
                        }

                        // Grouped rows
                        Repeater {
                            model: SoftwareBackend.homeGroups
                            delegate: ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 10
                                property var groupObj: modelData

                                RowLayout {
                                    Layout.fillWidth: true
                                    Label {
                                        text: groupObj.title || ""
                                        font.pixelSize: 18
                                        font.bold: true
                                        color: win.textPrimary
                                        Layout.fillWidth: true
                                    }
                                    Rectangle {
                                        Layout.preferredHeight: 28
                                        Layout.preferredWidth: seeAllLbl.implicitWidth + 16
                                        radius: 8
                                        color: seeHover.hovered ? win.cardHover : "transparent"
                                        HoverHandler { id: seeHover }
                                        TapHandler { onTapped: SoftwareBackend.activeGroup = groupObj.id }
                                        Label {
                                            id: seeAllLbl
                                            anchors.centerIn: parent
                                            text: "See all"
                                            font.pixelSize: 12
                                            font.weight: Font.DemiBold
                                            color: win.accent
                                        }
                                    }
                                }

                                GridLayout {
                                    Layout.fillWidth: true
                                    columns: parent.width >= 900 ? 3 : 2
                                    columnSpacing: 12
                                    rowSpacing: 10

                                    Repeater {
                                        model: groupObj.apps || []
                                        delegate: AppCard {
                                            Layout.fillWidth: true
                                            Layout.preferredHeight: 82
                                            app: modelData
                                        }
                                    }
                                }
                            }
                        }

                        Item { height: 12 }
                    }
                }

                // ---------------------------------------------------------
                // 2. CATEGORY / SEARCH RESULTS (bulletproof ScrollView + GridLayout)
                // ---------------------------------------------------------
                ScrollView {
                    anchors.fill: parent
                    anchors.leftMargin: 18
                    anchors.rightMargin: 18
                    anchors.bottomMargin: 14
                    visible: !win.hasDetails() && (SoftwareBackend.activeTab === "group" || SoftwareBackend.activeTab === "search")
                    clip: true
                    contentWidth: availableWidth

                    ColumnLayout {
                        width: parent.width
                        spacing: 14

                        RowLayout {
                            Layout.fillWidth: true
                            Label {
                                text: SoftwareBackend.activeTab === "search"
                                      ? ("Results for \"" + SoftwareBackend.searchQuery + "\"")
                                      : SoftwareBackend.groupTitle(SoftwareBackend.activeGroup)
                                font.pixelSize: 20
                                font.bold: true
                                color: win.textPrimary
                                Layout.fillWidth: true
                                elide: Text.ElideRight
                            }
                            Label {
                                text: SoftwareBackend.totalResults + (SoftwareBackend.totalResults === 1 ? " app" : " apps")
                                font.pixelSize: 12
                                color: win.textMuted
                            }
                        }

                        GridLayout {
                            Layout.fillWidth: true
                            visible: SoftwareBackend.searchResults.length > 0
                            columns: parent.width >= 900 ? 3 : 2
                            columnSpacing: 12
                            rowSpacing: 10

                            Repeater {
                                model: SoftwareBackend.searchResults
                                delegate: AppCard {
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: 82
                                    app: modelData
                                }
                            }
                        }

                        // Empty search state
                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.topMargin: 80
                            visible: SoftwareBackend.searchResults.length === 0 && !SoftwareBackend.busy
                            spacing: 8
                            Label {
                                Layout.alignment: Qt.AlignHCenter
                                text: "No apps found"
                                font.pixelSize: 18
                                font.bold: true
                                color: win.textPrimary
                            }
                            Label {
                                Layout.alignment: Qt.AlignHCenter
                                text: "Try a shorter word, like \"music\", \"browser\", or \"photo\"."
                                font.pixelSize: 13
                                color: win.textMuted
                            }
                        }

                        Item { height: 12 }
                    }
                }

                // ---------------------------------------------------------
                // 3. APP DETAILS VIEW
                // ---------------------------------------------------------
                ScrollView {
                    id: detailsView
                    anchors.fill: parent
                    anchors.leftMargin: 18
                    anchors.rightMargin: 18
                    anchors.bottomMargin: 14
                    visible: win.hasDetails()
                    clip: true
                    contentWidth: availableWidth

                    property var app: SoftwareBackend.selectedApp
                    property var job: win.hasDetails() ? win.appJob(app.id || "") : null
                    property bool isRunning: job !== null && job.running === true
                    property bool isInstalled: win.hasDetails() && (app.installed === true || SoftwareBackend.isAppInstalled(app.id || ""))

                    ColumnLayout {
                        width: Math.min(parent.width, 820)
                        anchors.horizontalCenter: parent.horizontalCenter
                        spacing: 18

                        // Header card
                        Rectangle {
                            Layout.fillWidth: true
                            implicitHeight: detHdr.implicitHeight + 36
                            radius: 16
                            color: win.cardBg
                            border.color: win.rimBright
                            border.width: 1

                            RowLayout {
                                id: detHdr
                                anchors.fill: parent
                                anchors.margins: 18
                                spacing: 18

                                Image {
                                    Layout.preferredWidth: 88
                                    Layout.preferredHeight: 88
                                    source: win.iconUrl(detailsView.app.icon, detailsView.app.id, detailsView.app.name)
                                    sourceSize: Qt.size(176, 176)
                                    fillMode: Image.PreserveAspectFit
                                    smooth: true
                                    mipmap: true
                                }

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 5
                                    RowLayout {
                                        spacing: 8
                                        Label {
                                            text: detailsView.app.name || ""
                                            font.pixelSize: 26
                                            font.bold: true
                                            color: win.textPrimary
                                        }
                                        Rectangle {
                                            visible: detailsView.app.verified === true
                                            radius: 10
                                            color: Qt.rgba(0.04, 0.52, 1.0, 0.18)
                                            implicitWidth: verRow.implicitWidth + 14
                                            implicitHeight: 22
                                            Row {
                                                id: verRow
                                                anchors.centerIn: parent
                                                spacing: 4
                                                NavGlyph { anchors.verticalCenter: parent.verticalCenter; name: "check"; size: 12; color: win.dark ? "#69B6FF" : "#0060DF" }
                                                Label {
                                                    anchors.verticalCenter: parent.verticalCenter
                                                    text: "Verified"
                                                    font.pixelSize: 11
                                                    font.bold: true
                                                    color: win.dark ? "#69B6FF" : "#0060DF"
                                                }
                                            }
                                        }
                                    }
                                    Label {
                                        text: detailsView.app.developer || ""
                                        font.pixelSize: 13
                                        font.weight: Font.Medium
                                        color: win.accent
                                        visible: text.length > 0
                                    }
                                    Label {
                                        text: detailsView.app.summary || ""
                                        font.pixelSize: 14
                                        color: win.textMuted
                                        wrapMode: Text.WordWrap
                                        Layout.fillWidth: true
                                    }

                                    // Action buttons row
                                    RowLayout {
                                        Layout.topMargin: 8
                                        spacing: 10

                                        Rectangle {
                                            visible: !detailsView.isRunning
                                            Layout.preferredHeight: 36
                                            Layout.preferredWidth: 112
                                            radius: 18
                                            color: detailsView.isInstalled ? win.okCol : win.accent
                                            Label {
                                                anchors.centerIn: parent
                                                text: detailsView.isInstalled ? "Open" : "Get"
                                                font.pixelSize: 14
                                                font.bold: true
                                                color: "#FFFFFF"
                                            }
                                            TapHandler {
                                                onTapped: {
                                                    var a = detailsView.app
                                                    if (detailsView.isInstalled) SoftwareBackend.launchApp(a.id)
                                                    else SoftwareBackend.installOffer("flatpak", a.id, a.name)
                                                }
                                            }
                                        }

                                        // Progress bar when installing
                                        RowLayout {
                                            visible: detailsView.isRunning
                                            spacing: 10
                                            Rectangle {
                                                Layout.preferredWidth: 190
                                                height: 10
                                                radius: 5
                                                color: win.dark ? Qt.rgba(1, 1, 1, 0.14) : Qt.rgba(0, 0, 0, 0.10)
                                                Rectangle {
                                                    height: parent.height
                                                    radius: 5
                                                    width: parent.width * Math.max(0.06, ((detailsView.job ? detailsView.job.progress : 0) / 100.0))
                                                    color: win.accent
                                                }
                                            }
                                            Label {
                                                text: (detailsView.job ? detailsView.job.progress : 0) + "%"
                                                font.pixelSize: 12
                                                font.bold: true
                                                color: win.textPrimary
                                            }
                                            Rectangle {
                                                Layout.preferredHeight: 30
                                                Layout.preferredWidth: 68
                                                radius: 8
                                                color: win.cardBg
                                                border.color: win.rimCol
                                                Label { anchors.centerIn: parent; text: "Cancel"; font.pixelSize: 12; color: win.textPrimary }
                                                TapHandler { onTapped: SoftwareBackend.cancelJob(detailsView.job.job_id) }
                                            }
                                        }

                                        Rectangle {
                                            visible: detailsView.isInstalled && !detailsView.isRunning
                                            Layout.preferredHeight: 36
                                            Layout.preferredWidth: 92
                                            radius: 18
                                            color: rmDetHover.hovered ? "#30FF453A" : win.cardBg
                                            border.color: win.rimCol
                                            HoverHandler { id: rmDetHover }
                                            Label { anchors.centerIn: parent; text: "Remove"; font.pixelSize: 13; color: win.errCol }
                                            TapHandler { onTapped: win.pendingRemoval = detailsView.app }
                                        }
                                    }
                                }
                            }
                        }

                        // Quick metadata strip
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 12

                            Repeater {
                                model: {
                                    var a = SoftwareBackend.selectedApp || {}
                                    var items = []
                                    var sz = win.fmtSize(a.download_bytes)
                                    if (sz) items.push({ k: "Download size", v: sz })
                                    if (a.version) items.push({ k: "Version", v: a.version })
                                    if (a.developer) items.push({ k: "Maker", v: a.developer })
                                    if (a.license) items.push({ k: "License", v: a.license })
                                    if (SoftwareBackend.advancedMode && a.id) items.push({ k: "App ID", v: a.id })
                                    return items
                                }
                                Rectangle {
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: 58
                                    radius: 12
                                    color: win.cardBg
                                    border.color: win.rimCol
                                    ColumnLayout {
                                        anchors.centerIn: parent
                                        spacing: 2
                                        Label { text: modelData.k; font.pixelSize: 10; color: win.textMuted; Layout.alignment: Qt.AlignHCenter }
                                        Label {
                                            text: modelData.v
                                            font.pixelSize: 13
                                            font.bold: true
                                            color: win.textPrimary
                                            elide: Text.ElideRight
                                            Layout.alignment: Qt.AlignHCenter
                                            Layout.maximumWidth: 160
                                        }
                                    }
                                }
                            }
                        }

                        // Screenshots strip
                        ColumnLayout {
                            Layout.fillWidth: true
                            visible: (SoftwareBackend.selectedApp.screenshots || []).length > 0
                            spacing: 8
                            Label { text: "Preview"; font.pixelSize: 16; font.bold: true; color: win.textPrimary }
                            Flickable {
                                Layout.fillWidth: true
                                Layout.preferredHeight: 200
                                contentWidth: shotRow.implicitWidth
                                clip: true
                                Row {
                                    id: shotRow
                                    spacing: 12
                                    Repeater {
                                        model: SoftwareBackend.selectedApp.screenshots || []
                                        Rectangle {
                                            width: 320; height: 190
                                            radius: 12
                                            color: win.cardBg
                                            border.color: win.rimCol
                                            clip: true
                                            Image { anchors.fill: parent; source: modelData; fillMode: Image.PreserveAspectCrop; asynchronous: true }
                                        }
                                    }
                                }
                            }
                        }

                        // About description
                        Rectangle {
                            Layout.fillWidth: true
                            implicitHeight: descCol.implicitHeight + 28
                            radius: 14
                            color: win.cardBg
                            border.color: win.rimCol
                            ColumnLayout {
                                id: descCol
                                anchors.fill: parent
                                anchors.margins: 14
                                spacing: 8
                                Label { text: "About " + (SoftwareBackend.selectedApp.name || ""); font.pixelSize: 16; font.bold: true; color: win.textPrimary }
                                Label {
                                    Layout.fillWidth: true
                                    text: (SoftwareBackend.selectedApp.description || "").length > 0
                                          ? SoftwareBackend.selectedApp.description
                                          : (SoftwareBackend.selectedApp.summary || "Install this app safely in one click. You can remove it anytime and keep your files.")
                                    font.pixelSize: 13
                                    lineHeight: 1.35
                                    color: win.textMuted
                                    wrapMode: Text.WordWrap
                                }
                            }
                        }

                        Item { height: 16 }
                    }
                }

                // ---------------------------------------------------------
                // 4. INSTALLED APPS (ScrollView + Repeater for reliable rendering)
                // ---------------------------------------------------------
                ScrollView {
                    anchors.fill: parent
                    anchors.leftMargin: 18
                    anchors.rightMargin: 18
                    anchors.bottomMargin: 14
                    visible: !win.hasDetails() && SoftwareBackend.activeTab === "installed"
                    clip: true
                    contentWidth: availableWidth

                    ColumnLayout {
                        width: parent.width
                        spacing: 12

                        RowLayout {
                            Layout.fillWidth: true
                            Label { text: "Installed apps"; font.pixelSize: 20; font.bold: true; color: win.textPrimary; Layout.fillWidth: true }
                            Label {
                                text: SoftwareBackend.installedApps.length + (SoftwareBackend.installedApps.length === 1 ? " app" : " apps")
                                font.pixelSize: 12
                                color: win.textMuted
                            }
                        }

                        Repeater {
                            model: SoftwareBackend.installedApps
                            delegate: Rectangle {
                                Layout.fillWidth: true
                                Layout.preferredHeight: 68
                                radius: 13
                                color: win.cardBg
                                border.color: win.rimCol
                                property var appObj: modelData.Active || modelData

                                Image {
                                    id: iIcon
                                    anchors.left: parent.left
                                    anchors.leftMargin: 12
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: 42; height: 42
                                    source: win.iconUrl(appObj.icon || "", appObj.flatpak_id || appObj.id || "", appObj.name || appObj.id || "")
                                    sourceSize: Qt.size(84, 84)
                                    fillMode: Image.PreserveAspectFit
                                    smooth: true
                                }

                                Row {
                                    id: iBtns
                                    anchors.right: parent.right
                                    anchors.rightMargin: 12
                                    anchors.verticalCenter: parent.verticalCenter
                                    spacing: 8
                                    Rectangle {
                                        width: 64; height: 30; radius: 15
                                        color: win.accent
                                        Label { anchors.centerIn: parent; text: "Open"; font.pixelSize: 12; font.bold: true; color: "#FFFFFF" }
                                        TapHandler { onTapped: SoftwareBackend.launchApp(appObj.flatpak_id || appObj.id || "") }
                                    }
                                    Rectangle {
                                        width: 74; height: 30; radius: 15
                                        color: rmRowHover.hovered ? "#2EFF453A" : "transparent"
                                        border.color: win.rimCol
                                        HoverHandler { id: rmRowHover }
                                        Label { anchors.centerIn: parent; text: "Remove"; font.pixelSize: 12; color: win.errCol }
                                        TapHandler { onTapped: win.pendingRemoval = appObj }
                                    }
                                }

                                Column {
                                    anchors.left: iIcon.right
                                    anchors.leftMargin: 12
                                    anchors.right: iBtns.left
                                    anchors.rightMargin: 12
                                    anchors.verticalCenter: parent.verticalCenter
                                    spacing: 2
                                    Text {
                                        width: parent.width
                                        text: appObj.name || appObj.id || "App"
                                        font.pixelSize: 14
                                        font.bold: true
                                        color: win.textPrimary
                                        elide: Text.ElideRight
                                    }
                                    Text {
                                        width: parent.width
                                        text: SoftwareBackend.advancedMode
                                              ? ((appObj.id || "") + " · " + (appObj.backend || ""))
                                              : (appObj.comment || "Ready to open")
                                        font.pixelSize: 11
                                        color: win.textMuted
                                        elide: Text.ElideRight
                                    }
                                }
                            }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.topMargin: 80
                            visible: SoftwareBackend.installedApps.length === 0
                            spacing: 6
                            Label { Layout.alignment: Qt.AlignHCenter; text: "No extra apps installed yet"; font.pixelSize: 17; font.bold: true; color: win.textPrimary }
                            Label { Layout.alignment: Qt.AlignHCenter; text: "Apps you add from Discover will appear here."; font.pixelSize: 13; color: win.textMuted }
                        }

                        Item { height: 12 }
                    }
                }

                // ---------------------------------------------------------
                // 5. UPDATES
                // ---------------------------------------------------------
                ColumnLayout {
                    id: updatesView
                    anchors.fill: parent
                    anchors.leftMargin: 18
                    anchors.rightMargin: 18
                    anchors.bottomMargin: 14
                    visible: !win.hasDetails() && SoftwareBackend.activeTab === "updates"
                    spacing: 12

                    property var allJob: win.appJob("all-apps")
                    property bool updatingAll: allJob !== null && allJob.running === true

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 10
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            Label { text: "App Updates"; font.pixelSize: 20; font.bold: true; color: win.textPrimary }
                            Label {
                                text: SoftwareBackend.checkingUpdates
                                      ? "Checking for updates…"
                                      : (SoftwareBackend.updatesError.length > 0
                                         ? SoftwareBackend.updatesError
                                         : (SoftwareBackend.updatesList.length > 0
                                            ? (SoftwareBackend.updatesList.length + " update(s) ready")
                                            : "All your apps are up to date."))
                                font.pixelSize: 12
                                color: SoftwareBackend.updatesError.length > 0 ? win.errCol : win.textMuted
                                wrapMode: Text.WordWrap
                                Layout.fillWidth: true
                            }
                        }
                        Rectangle {
                            Layout.preferredHeight: 34
                            Layout.preferredWidth: chkLbl.implicitWidth + 28
                            radius: 9
                            color: chkHover.hovered ? win.cardHover : win.cardBg
                            border.color: win.rimCol
                            HoverHandler { id: chkHover }
                            TapHandler { enabled: !SoftwareBackend.checkingUpdates; onTapped: SoftwareBackend.checkUpdates() }
                            Label { id: chkLbl; anchors.centerIn: parent; text: "Check Now"; font.pixelSize: 12; font.weight: Font.Medium; color: win.textPrimary }
                        }
                        Rectangle {
                            visible: SoftwareBackend.updatesList.length > 0 && !updatesView.updatingAll
                            Layout.preferredHeight: 34
                            Layout.preferredWidth: upAllLbl.implicitWidth + 28
                            radius: 9
                            color: win.accent
                            Label { id: upAllLbl; anchors.centerIn: parent; text: "Update All"; font.pixelSize: 12; font.bold: true; color: "#FFFFFF" }
                            TapHandler { onTapped: SoftwareBackend.updateAll() }
                        }
                    }

                    Rectangle {
                        visible: updatesView.updatingAll
                        Layout.fillWidth: true
                        height: 50
                        radius: 12
                        color: win.cardBg
                        border.color: win.accent
                        RowLayout {
                            anchors.fill: parent
                            anchors.margins: 12
                            spacing: 12
                            Label { text: "Updating your apps…"; font.pixelSize: 13; font.bold: true; color: win.textPrimary }
                            Rectangle {
                                Layout.fillWidth: true
                                height: 8; radius: 4
                                color: win.dark ? Qt.rgba(1, 1, 1, 0.14) : Qt.rgba(0, 0, 0, 0.10)
                                Rectangle {
                                    height: parent.height; radius: 4
                                    width: parent.width * Math.max(0.05, ((updatesView.allJob ? updatesView.allJob.progress : 0) / 100.0))
                                    color: win.accent
                                }
                            }
                            Label { text: (updatesView.allJob ? updatesView.allJob.progress : 0) + "%"; font.pixelSize: 12; font.bold: true; color: win.textPrimary }
                        }
                    }

                    ListView {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        spacing: 8
                        visible: count > 0
                        model: SoftwareBackend.updatesList
                        delegate: Rectangle {
                            width: ListView.view.width
                            height: 68
                            radius: 13
                            color: win.cardBg
                            border.color: win.rimCol
                            property var uJob: win.appJob(modelData.id || "")
                            property bool isUp: uJob !== null && uJob.running === true
                            RowLayout {
                                anchors.fill: parent
                                anchors.margins: 12
                                spacing: 12
                                Image {
                                    Layout.preferredWidth: 42; Layout.preferredHeight: 42
                                    source: win.iconUrl(modelData.icon, modelData.id, modelData.name)
                                    sourceSize: Qt.size(84, 84)
                                    fillMode: Image.PreserveAspectFit
                                    smooth: true
                                }
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 1
                                    Label { text: modelData.name || modelData.id; font.pixelSize: 14; font.bold: true; color: win.textPrimary }
                                    Label {
                                        text: modelData.version ? ("New version " + modelData.version) : (modelData.summary || "Update ready")
                                        font.pixelSize: 11; color: win.textMuted; elide: Text.ElideRight; Layout.fillWidth: true
                                    }
                                }
                                Rectangle {
                                    Layout.preferredHeight: 30
                                    Layout.preferredWidth: 74
                                    radius: 15
                                    color: isUp ? win.cardBg : win.accent
                                    border.color: isUp ? win.rimCol : "transparent"
                                    Label {
                                        anchors.centerIn: parent
                                        text: isUp ? ((uJob ? uJob.progress : 0) + "%") : "Update"
                                        font.pixelSize: 12; font.bold: true
                                        color: isUp ? win.textMuted : "#FFFFFF"
                                    }
                                    TapHandler { enabled: !isUp; onTapped: SoftwareBackend.updateApp(modelData.id, modelData.name) }
                                }
                            }
                        }
                    }

                    // Active & recent jobs (Advanced mode only)
                    ColumnLayout {
                        Layout.fillWidth: true
                        visible: SoftwareBackend.advancedMode && SoftwareBackend.activeJobs.length > 0
                        spacing: 6
                        Label { text: "Recent background jobs"; font.pixelSize: 13; font.bold: true; color: win.textMuted }
                        Repeater {
                            model: SoftwareBackend.activeJobs.slice(0, 6)
                            Rectangle {
                                Layout.fillWidth: true
                                height: 42
                                radius: 10
                                color: win.cardBg
                                border.color: win.rimCol
                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 12; anchors.rightMargin: 12
                                    Label { Layout.fillWidth: true; text: (modelData.job_id || "") + " · " + (modelData.phase || ""); font.pixelSize: 11; color: win.textPrimary; elide: Text.ElideRight }
                                    Rectangle {
                                        visible: modelData.phase === "pending" || modelData.phase === "staging"
                                        width: 58; height: 24; radius: 6
                                        color: win.cardBg; border.color: win.rimCol
                                        Label { anchors.centerIn: parent; text: "Cancel"; font.pixelSize: 11; color: win.textPrimary }
                                        TapHandler { onTapped: SoftwareBackend.cancelJob(modelData.job_id) }
                                    }
                                }
                            }
                        }
                    }

                    Item { Layout.fillHeight: true; visible: SoftwareBackend.updatesList.length === 0 }
                }

                // ---------------------------------------------------------
                // 6. SOURCES & SYSTEM (Advanced mode only)
                // ---------------------------------------------------------
                ScrollView {
                    anchors.fill: parent
                    anchors.leftMargin: 18
                    anchors.rightMargin: 18
                    anchors.bottomMargin: 14
                    visible: !win.hasDetails() && SoftwareBackend.activeTab === "sources" && SoftwareBackend.advancedMode
                    clip: true
                    contentWidth: availableWidth
                    ColumnLayout {
                        width: parent.width
                        spacing: 10
                        Label { text: "Sources & System Compatibility"; font.pixelSize: 20; font.bold: true; color: win.textPrimary }
                        Repeater {
                            model: SoftwareBackend.sources
                            Rectangle {
                                Layout.fillWidth: true
                                implicitHeight: srcCol.implicitHeight + 22
                                radius: 12
                                color: win.cardBg
                                border.color: win.rimCol
                                ColumnLayout {
                                    id: srcCol
                                    anchors.fill: parent
                                    anchors.margins: 11
                                    spacing: 2
                                    Label { text: modelData.name + "  [" + modelData.route + "]"; font.bold: true; color: win.textPrimary; font.pixelSize: 13 }
                                    Label { text: modelData.policy; font.pixelSize: 11; color: win.textMuted; wrapMode: Text.WordWrap; Layout.fillWidth: true }
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    // Remove confirmation sheet
    Rectangle {
        anchors.fill: parent
        color: "#88000000"
        visible: win.pendingRemoval !== null
        MouseArea { anchors.fill: parent; onClicked: win.pendingRemoval = null }

        Rectangle {
            anchors.centerIn: parent
            width: 440
            height: remCol.implicitHeight + 44
            radius: 16
            color: win.dark ? "#1B2235" : "#FFFFFF"
            border.color: win.rimBright
            MouseArea { anchors.fill: parent }
            ColumnLayout {
                id: remCol
                anchors.fill: parent
                anchors.margins: 22
                spacing: 12
                Label {
                    text: "Remove " + (win.pendingRemoval ? (win.pendingRemoval.name || win.pendingRemoval.id) : "") + "?"
                    font.pixelSize: 18
                    font.bold: true
                    color: win.textPrimary
                    wrapMode: Text.WordWrap
                    Layout.fillWidth: true
                }
                Label {
                    text: "Your documents, photos, and saved settings stay safe on this computer. You can install this app again anytime."
                    font.pixelSize: 13
                    color: win.textMuted
                    wrapMode: Text.WordWrap
                    Layout.fillWidth: true
                }
                RowLayout {
                    Layout.fillWidth: true
                    Layout.topMargin: 6
                    spacing: 10
                    Item { Layout.fillWidth: true }
                    Rectangle {
                        Layout.preferredHeight: 34
                        Layout.preferredWidth: 78
                        radius: 9
                        color: win.cardBg
                        border.color: win.rimCol
                        Label { anchors.centerIn: parent; text: "Cancel"; font.pixelSize: 13; color: win.textPrimary }
                        TapHandler { onTapped: win.pendingRemoval = null }
                    }
                    Rectangle {
                        Layout.preferredHeight: 34
                        Layout.preferredWidth: 112
                        radius: 9
                        color: win.errCol
                        Label { anchors.centerIn: parent; text: "Remove App"; font.pixelSize: 13; font.bold: true; color: "#FFFFFF" }
                        TapHandler {
                            onTapped: {
                                var target = win.pendingRemoval.flatpak_id || win.pendingRemoval.id
                                SoftwareBackend.removeApp(target, "uninstall_provider", true)
                                win.pendingRemoval = null
                            }
                        }
                    }
                }
            }
        }
    }
}
