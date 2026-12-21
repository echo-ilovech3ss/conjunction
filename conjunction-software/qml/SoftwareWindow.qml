import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Conjunction.Design

ApplicationWindow {
    id: win
    visible: true
    width: 1080
    height: 640
    minimumWidth: 820
    minimumHeight: 500
    title: "Software"
    color: "transparent"

    property var selectedProduct: null
    property var pendingRemoval: null

    readonly property bool dark: SoftwareBackend.isDark
    readonly property color bgBase: dark ? "#0D1322" : "#E8EEF7"
    readonly property color cardBg: dark ? Qt.rgba(1, 1, 1, 0.065) : Qt.rgba(1, 1, 1, 0.68)
    readonly property color cardHover: dark ? Qt.rgba(1, 1, 1, 0.11) : Qt.rgba(1, 1, 1, 0.85)
    readonly property color rimCol: dark ? Qt.rgba(1, 1, 1, 0.14) : Qt.rgba(0, 0, 0, 0.09)
    readonly property color rimBright: dark ? Qt.rgba(1, 1, 1, 0.24) : Qt.rgba(1, 1, 1, 0.9)
    readonly property color textPrimary: dark ? "#F5F7FC" : "#141924"
    readonly property color textMuted: dark ? "#9AA6BC" : "#535F73"
    readonly property color accent: "#0A84FF"
    readonly property color okCol: "#30D158"
    readonly property color errCol: "#FF453A"

    function routeLabel(route) {
        switch (route) {
        case "native_linux": return "Native Linux"
        case "windows_wine": return "Windows via Wine"
        case "windows_translated": return "Translated (FEX + Wine)"
        case "android_container": return "Android (Waydroid)"
        case "paired_mac": return "On your Mac"
        case "paired_mac_vm": return "Mac VM"
        default: return "Unavailable"
        }
    }

    function iconCandidatesFor(iconRef, upstreamId, name, productId, provider) {
        var list = []
        function add(v) {
            if (!v) return
            var parts = String(v).split(",")
            for (var i = 0; i < parts.length; ++i) {
                var s = parts[i].trim()
                if (s && list.indexOf(s) === -1) list.push(s)
            }
        }
        add(iconRef)
        add(upstreamId)
        var n = (name || "").toLowerCase()
        var p = (productId || "").toLowerCase()
        if (n) {
            add(n)
            // Try base package name without -libs/-devel/-common/-glib suffixes
            var stripped = n.replace(/-(libs|devel|common|glib|data|langpacks|core|utils)$/, "")
            if (stripped !== n) add(stripped)
        }
        if (n.indexOf("firefox") !== -1 || p.indexOf("firefox") !== -1) add("firefox,org.mozilla.firefox,internet-web-browser")
        else if (n.indexOf("gimp") !== -1 || p.indexOf("gimp") !== -1) add("gimp,org.gimp.GIMP,applications-graphics")
        else if (n.indexOf("vlc") !== -1 || p.indexOf("vlc") !== -1) add("vlc,org.videolan.VLC,multimedia-video-player")
        else if (n.indexOf("steam") !== -1 || p.indexOf("steam") !== -1) add("steam,com.valvesoftware.Steam,applications-games")
        else if (n.indexOf("lutris") !== -1 || p.indexOf("lutris") !== -1) add("lutris,net.lutris.Lutris,applications-games")
        else if (n.indexOf("notepad") !== -1) add("accessories-text-editor,text-editor")
        else if (n.indexOf("newpipe") !== -1) add("org.schabi.newpipe,multimedia-video-player")
        else if (n.indexOf("xcode") !== -1 || provider === "mac_paired") add("applications-development,xcode")
        else if (provider === "homebrew") add("utilities-terminal")
        else if (provider === "windows") add("wine,application-x-ms-dos-executable")
        return list.join(",")
    }

    function iconUrlFor(iconRef, upstreamId, name, productId, provider) {
        var cands = iconCandidatesFor(iconRef, upstreamId, name, productId, provider)
        var lbl = name || upstreamId || productId || "App"
        return "image://icon/" + encodeURIComponent(cands) + "?label=" + encodeURIComponent(lbl)
    }

    function fmtBytes(n) {
        if (!n || n <= 0) return "—"
        if (n >= 1048576) return (n / 1048576).toFixed(1) + " MB"
        if (n >= 1024) return (n / 1024).toFixed(0) + " KB"
        return n + " B"
    }

    Shortcut {
        sequence: "Ctrl+F"
        onActivated: {
            SoftwareBackend.activeTab = "explore"
            searchInput.forceActiveFocus()
        }
    }
    Shortcut {
        sequence: "Escape"
        onActivated: {
            win.selectedProduct = null
            win.pendingRemoval = null
        }
    }

    // Cosmic translucent backdrop so Liquid Glass refraction/sheen always reads cleanly
    Item {
        id: bgLayer
        anchors.fill: parent
        Rectangle {
            anchors.fill: parent
            gradient: Gradient {
                orientation: Gradient.Vertical
                GradientStop { position: 0.0; color: win.dark ? "#0B1630" : "#EDF3FB" }
                GradientStop { position: 0.55; color: win.dark ? "#111B33" : "#E1EAF6" }
                GradientStop { position: 1.0; color: win.dark ? "#0D111F" : "#D8E4F3" }
            }
        }
        // Soft radial ambient blooms (zero hard circle edges)
        Canvas {
            anchors.fill: parent
            onPaint: {
                var ctx = getContext("2d")
                ctx.clearRect(0, 0, width, height)
                var g1 = ctx.createRadialGradient(width * 0.10, height * 0.12, 0, width * 0.10, height * 0.12, width * 0.36)
                g1.addColorStop(0.0, win.dark ? "rgba(0, 180, 255, 0.28)" : "rgba(0, 180, 255, 0.24)")
                g1.addColorStop(1.0, "rgba(0, 180, 255, 0.0)")
                ctx.fillStyle = g1
                ctx.fillRect(0, 0, width, height)

                var g2 = ctx.createRadialGradient(width * 0.86, height * 0.82, 0, width * 0.86, height * 0.82, width * 0.34)
                g2.addColorStop(0.0, win.dark ? "rgba(155, 92, 255, 0.24)" : "rgba(155, 92, 255, 0.20)")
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
            Layout.preferredWidth: 232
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

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 14
                spacing: 6

                RowLayout {
                    spacing: 10
                    Layout.bottomMargin: 10
                    Layout.leftMargin: 4
                    Image {
                        width: 28; height: 28
                        source: "image://icon/system-software-install,applications-software"
                        sourceSize: Qt.size(56, 56)
                        fillMode: Image.PreserveAspectFit
                        smooth: true
                    }
                    Label {
                        text: "Software"
                        font.pixelSize: 20
                        font.bold: true
                        color: win.textPrimary
                    }
                }

                Repeater {
                    model: [
                        { id: "explore", label: "Explore", glyph: "compass" },
                        { id: "installed", label: "Installed", glyph: "grid" },
                        { id: "updates", label: "Activity & Jobs", glyph: "download" },
                        { id: "sources", label: "Sources & Compat", glyph: "layers" }
                    ]
                    Button {
                        Layout.fillWidth: true
                        height: 36
                        text: modelData.label
                        onClicked: SoftwareBackend.activeTab = modelData.id
                        background: Rectangle {
                            radius: 9
                            color: SoftwareBackend.activeTab === modelData.id
                                   ? win.accent
                                   : (parent.hovered ? win.cardHover : "transparent")
                            border.color: SoftwareBackend.activeTab === modelData.id
                                          ? Qt.rgba(1, 1, 1, 0.25) : "transparent"
                        }
                        contentItem: RowLayout {
                            spacing: 9
                            Item { width: 4 }
                            Icon {
                                name: modelData.glyph
                                size: 15
                                color: SoftwareBackend.activeTab === modelData.id ? "#FFFFFF" : win.textMuted
                            }
                            Label {
                                Layout.fillWidth: true
                                text: parent.parent.text
                                color: SoftwareBackend.activeTab === modelData.id ? "#FFFFFF" : win.textPrimary
                                font.pixelSize: 13
                                font.weight: SoftwareBackend.activeTab === modelData.id ? Font.DemiBold : Font.Normal
                                verticalAlignment: Text.AlignVCenter
                            }
                        }
                    }
                }

                Item { Layout.fillHeight: true }

                Button {
                    Layout.fillWidth: true
                    height: 34
                    text: SoftwareBackend.busy ? "Refreshing..." : "Refresh Catalog"
                    enabled: !SoftwareBackend.busy
                    onClicked: SoftwareBackend.rebuildLocalCatalog()
                    background: Rectangle {
                        radius: 9
                        color: parent.hovered ? win.cardHover : win.cardBg
                        border.color: win.rimCol
                    }
                    contentItem: RowLayout {
                        spacing: 6
                        Item { Layout.fillWidth: true }
                        Icon { name: "refresh"; size: 13; color: win.textPrimary }
                        Label {
                            text: parent.parent.text
                            color: win.textPrimary
                            font.pixelSize: 12
                            font.weight: Font.Medium
                        }
                        Item { Layout.fillWidth: true }
                    }
                }

                Label {
                    text: SoftwareBackend.totalResults + " verified products · exits on close"
                    font.pixelSize: 10
                    color: win.textMuted
                    wrapMode: Text.WordWrap
                    Layout.leftMargin: 4
                    Layout.topMargin: 4
                }
            }
        }

        // Main pane
        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 12

            RowLayout {
                Layout.fillWidth: true
                Layout.margins: 16
                Layout.bottomMargin: 0
                spacing: 10

                Item {
                    Layout.fillWidth: true
                    height: 38
                    visible: SoftwareBackend.activeTab === "explore"

                    GlassSurface {
                        anchors.fill: parent
                        cornerRadius: 10
                        variant: "clear"
                        darkMode: win.dark
                        backdropItem: bgLayer
                        shadowPreset: "none"
                    }

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 12
                        anchors.rightMargin: 10
                        spacing: 8

                        Icon { name: "search"; size: 15; color: win.textMuted }

                        TextField {
                            id: searchInput
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            placeholderText: "Search apps, games, CLI tools (Ctrl+F)..."
                            text: SoftwareBackend.searchQuery
                            onTextChanged: SoftwareBackend.searchQuery = text
                            color: win.textPrimary
                            placeholderTextColor: win.textMuted
                            background: Item {}
                            font.pixelSize: 13
                        }
                    }
                }

                Row {
                    visible: SoftwareBackend.activeTab === "explore"
                    spacing: 5
                    Repeater {
                        model: [
                            { id: "all", label: "All" },
                            { id: "apps", label: "Apps" },
                            { id: "games", label: "Games" },
                            { id: "cli", label: "CLI" }
                        ]
                        Button {
                            text: modelData.label
                            height: 36
                            onClicked: SoftwareBackend.activeCategory = modelData.id
                            background: Rectangle {
                                radius: 9
                                color: SoftwareBackend.activeCategory === modelData.id ? win.accent : win.cardBg
                                border.color: SoftwareBackend.activeCategory === modelData.id ? win.rimBright : win.rimCol
                            }
                            contentItem: Label {
                                leftPadding: 11
                                rightPadding: 11
                                text: parent.text
                                color: SoftwareBackend.activeCategory === modelData.id ? "#FFFFFF" : win.textPrimary
                                font.pixelSize: 12
                                font.weight: Font.Medium
                                verticalAlignment: Text.AlignVCenter
                            }
                        }
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.leftMargin: 16
                Layout.rightMargin: 16
                visible: SoftwareBackend.lastError.length > 0 || SoftwareBackend.lastMessage.length > 0
                implicitHeight: statusLbl.implicitHeight + 14
                radius: 10
                color: SoftwareBackend.lastError.length > 0 ? "#28FF453A" : "#2230D158"
                border.color: SoftwareBackend.lastError.length > 0 ? win.errCol : win.okCol
                Label {
                    id: statusLbl
                    anchors.fill: parent
                    anchors.margins: 7
                    text: SoftwareBackend.lastError.length > 0 ? SoftwareBackend.lastError : SoftwareBackend.lastMessage
                    color: SoftwareBackend.lastError.length > 0 ? win.errCol : win.okCol
                    font.pixelSize: 12
                    wrapMode: Text.WordWrap
                }
            }

            // Explore view with real MacTahoe / squircle icons + Liquid Glass cards
            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: SoftwareBackend.activeTab === "explore"

                ListView {
                    anchors.fill: parent
                    anchors.leftMargin: 16
                    anchors.rightMargin: 16
                    anchors.bottomMargin: 16
                    spacing: 9
                    clip: true
                    visible: count > 0
                    model: SoftwareBackend.searchResults

                    delegate: Item {
                        width: ListView.view.width
                        height: 82

                        Rectangle {
                            anchors.fill: parent
                            radius: 13
                            color: cardMouse.containsMouse ? win.cardHover : win.cardBg
                            border.color: cardMouse.containsMouse ? win.rimBright : win.rimCol
                            gradient: Gradient {
                                GradientStop { position: 0.0; color: cardMouse.containsMouse ? Qt.rgba(1, 1, 1, win.dark ? 0.14 : 0.88) : Qt.rgba(1, 1, 1, win.dark ? 0.09 : 0.72) }
                                GradientStop { position: 1.0; color: cardMouse.containsMouse ? Qt.rgba(1, 1, 1, win.dark ? 0.08 : 0.76) : Qt.rgba(1, 1, 1, win.dark ? 0.04 : 0.58) }
                            }
                        }

                        MouseArea {
                            id: cardMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: win.selectedProduct = modelData
                        }

                        RowLayout {
                            anchors.fill: parent
                            anchors.margins: 13
                            spacing: 14

                            // Real app icon (.desktop / AppStream / MacTahoe / .app bundle) or distinct per-app squircle monogram
                            Image {
                                width: 48
                                height: 48
                                Layout.preferredWidth: 48
                                Layout.preferredHeight: 48
                                source: win.iconUrlFor(
                                    modelData.icon_ref || "",
                                    modelData.primary_offer.key.upstream_id || "",
                                    modelData.display_name || "",
                                    modelData.product_id || "",
                                    modelData.primary_offer.key.provider || ""
                                )
                                sourceSize: Qt.size(96, 96)
                                fillMode: Image.PreserveAspectFit
                                smooth: true
                                mipmap: true
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 4
                                RowLayout {
                                    spacing: 8
                                    Label {
                                        text: modelData.display_name || ""
                                        font.pixelSize: 15
                                        font.bold: true
                                        color: win.textPrimary
                                    }
                                    Rectangle {
                                        radius: 6
                                        color: Qt.rgba(0.04, 0.52, 1.0, 0.22)
                                        border.color: Qt.rgba(0.04, 0.52, 1.0, 0.35)
                                        implicitWidth: badgeLbl.implicitWidth + 12
                                        implicitHeight: 20
                                        Label {
                                            id: badgeLbl
                                            anchors.centerIn: parent
                                            text: win.routeLabel(modelData.primary_offer.route)
                                            font.pixelSize: 10
                                            font.bold: true
                                            color: "#69B6FF"
                                        }
                                    }
                                }
                                Label {
                                    text: "Publisher: " + (modelData.publisher_id || "unknown")
                                          + "  ·  Source: " + (modelData.primary_offer.key.provider || "")
                                          + "  ·  License: " + (modelData.primary_offer.license || "")
                                          + "  ·  " + win.fmtBytes(modelData.primary_offer.download_bytes)
                                          + (modelData.all_offers && modelData.all_offers.length > 1
                                             ? ("  ·  " + modelData.all_offers.length + " sources") : "")
                                    font.pixelSize: 11
                                    color: win.textMuted
                                    elide: Text.ElideRight
                                    Layout.fillWidth: true
                                }
                            }

                            Button {
                                text: "Sources"
                                height: 32
                                onClicked: win.selectedProduct = modelData
                                background: Rectangle {
                                    radius: 8
                                    color: parent.hovered ? win.cardHover : win.cardBg
                                    border.color: win.rimCol
                                }
                                contentItem: Label {
                                    leftPadding: 10; rightPadding: 10
                                    text: parent.text; color: win.textPrimary; font.pixelSize: 12
                                    verticalAlignment: Text.AlignVCenter
                                }
                            }

                            Button {
                                height: 32
                                enabled: modelData.primary_offer.key.provider !== "fedora_base"
                                text: modelData.primary_offer.key.provider === "homebrew" ? "Copy CLI"
                                      : (modelData.primary_offer.key.provider === "mac_paired" ? "Pair Mac"
                                      : (modelData.primary_offer.key.provider === "fedora_base" ? "Installed" : "Get"))
                                onClicked: {
                                    var off = modelData.primary_offer
                                    if (off.key.provider === "homebrew") {
                                        SoftwareBackend.copyCliCommand(off.key.upstream_id)
                                    } else {
                                        SoftwareBackend.installOffer(off.key.provider, off.key.upstream_id, modelData.display_name)
                                    }
                                }
                                background: Rectangle {
                                    radius: 8
                                    color: parent.enabled ? win.accent : win.cardBg
                                    border.color: parent.enabled ? win.rimBright : win.rimCol
                                }
                                contentItem: Label {
                                    leftPadding: 12; rightPadding: 12
                                    text: parent.text
                                    color: parent.enabled ? "#FFFFFF" : win.textMuted
                                    font.pixelSize: 12
                                    font.bold: parent.enabled
                                    verticalAlignment: Text.AlignVCenter
                                }
                            }
                        }
                    }
                }

                Label {
                    anchors.centerIn: parent
                    visible: SoftwareBackend.searchResults.length === 0 && !SoftwareBackend.busy
                    text: SoftwareBackend.lastError.length > 0
                          ? "Daemon unavailable. Ensure conj-appd is running."
                          : "No matching products in local catalog."
                    color: win.textMuted
                    font.pixelSize: 14
                }
            }

            // Installed view
            ListView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.margins: 16
                visible: SoftwareBackend.activeTab === "installed"
                spacing: 8
                clip: true
                model: SoftwareBackend.installedApps

                delegate: Rectangle {
                    width: ListView.view.width
                    height: 70
                    radius: 12
                    color: win.cardBg
                    border.color: win.rimCol
                    property var appObj: modelData.Active || modelData

                    RowLayout {
                        anchors.fill: parent
                        anchors.margins: 12
                        spacing: 12
                        Image {
                            width: 40; height: 40
                            source: win.iconUrlFor(
                                appObj.icon || "",
                                appObj.flatpak_id || appObj.id || "",
                                appObj.name || appObj.id || "",
                                appObj.id || "",
                                appObj.backend || ""
                            )
                            sourceSize: Qt.size(80, 80)
                            fillMode: Image.PreserveAspectFit
                            smooth: true
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            Label { text: appObj.name || appObj.id || "App"; font.bold: true; color: win.textPrimary }
                            Label { text: (appObj.id || "") + "  ·  " + (appObj.backend || ""); font.pixelSize: 11; color: win.textMuted }
                        }
                        Button { text: "Open"; onClicked: SoftwareBackend.launchApp(appObj.id || "") }
                        Button { text: "Remove..."; onClicked: win.pendingRemoval = appObj }
                    }
                }
            }

            // Activity & Jobs view
            ListView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.margins: 16
                visible: SoftwareBackend.activeTab === "updates"
                spacing: 8
                clip: true
                model: SoftwareBackend.activeJobs

                delegate: Rectangle {
                    width: ListView.view.width
                    height: 72
                    radius: 12
                    color: win.cardBg
                    border.color: win.rimCol
                    RowLayout {
                        anchors.fill: parent
                        anchors.margins: 12
                        ColumnLayout {
                            Layout.fillWidth: true
                            Label { text: (modelData.job_id || "") + "  ·  " + (modelData.phase || ""); font.bold: true; color: win.textPrimary }
                            Label {
                                text: {
                                    var evs = modelData.events || []
                                    var last = evs.length > 0 ? evs[evs.length - 1] : null
                                    return last ? (last.error ? (last.message + ": " + last.error) : last.message) : ""
                                }
                                font.pixelSize: 11
                                color: modelData.phase === "failed" ? win.errCol : win.textMuted
                                wrapMode: Text.WordWrap
                                Layout.fillWidth: true
                            }
                        }
                        Button {
                            text: "Cancel"
                            visible: modelData.phase === "pending" || modelData.phase === "staging"
                            onClicked: SoftwareBackend.cancelJob(modelData.job_id)
                        }
                    }
                }
            }

            // Sources & Compatibility view
            ScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.margins: 16
                visible: SoftwareBackend.activeTab === "sources"
                clip: true

                ColumnLayout {
                    width: parent.width
                    spacing: 10

                    Repeater {
                        model: SoftwareBackend.sources
                        Rectangle {
                            Layout.fillWidth: true
                            height: 68
                            radius: 12
                            color: win.cardBg
                            border.color: win.rimCol
                            ColumnLayout {
                                anchors.fill: parent
                                anchors.margins: 12
                                spacing: 2
                                Label { text: modelData.name + "   [" + modelData.route + "]"; font.bold: true; color: win.textPrimary }
                                Label { text: modelData.policy; font.pixelSize: 11; color: win.textMuted; wrapMode: Text.WordWrap; Layout.fillWidth: true }
                            }
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: compatText.implicitHeight + 24
                        radius: 12
                        color: win.cardBg
                        border.color: win.rimCol
                        Label {
                            id: compatText
                            anchors.fill: parent
                            anchors.margins: 12
                            wrapMode: Text.WordWrap
                            color: win.textMuted
                            font.pixelSize: 12
                            text: {
                                var c = SoftwareBackend.compatReport
                                var lines = ["Live Host Readiness:"]
                                if (c.windows) lines.push("• Windows: wine=" + (c.windows.wine_version || c.windows.wine_binary || "missing") + "  ntsync=" + c.windows.ntsync_available)
                                if (c.android) lines.push("• Android (Waydroid): " + (c.android.eligible ? "Eligible" : "Needs setup — " + (c.android.blocking_reasons || []).join(", ")))
                                if (c.homebrew) lines.push("• Homebrew: " + (c.homebrew.safe_to_use ? "Ready" : c.homebrew.reason))
                                if (c.macos_local_guest) lines.push("• Local Apple Silicon macOS guest: Disabled (research-only; use a paired Mac for DMGs & macOS apps)")
                                lines.push("• Kernel-level apps (Windows .sys / ring-0 anti-cheat, macOS .kext / DriverKit): Unsupported in userspace compatibility layers.")
                                return lines.join("\n")
                            }
                        }
                    }
                }
            }
        }
    }

    // Source comparison modal
    Rectangle {
        anchors.fill: parent
        color: "#80000000"
        visible: win.selectedProduct !== null
        MouseArea { anchors.fill: parent; onClicked: win.selectedProduct = null }

        Item {
            anchors.centerIn: parent
            width: Math.min(win.width - 80, 620)
            height: Math.min(win.height - 80, 440)
            GlassSurface { anchors.fill: parent; cornerRadius: 16; variant: "regular"; darkMode: win.dark; backdropItem: bgLayer; shadowPreset: "popover" }
            MouseArea { anchors.fill: parent }

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 20
                spacing: 12

                RowLayout {
                    Layout.fillWidth: true
                    Label {
                        text: win.selectedProduct ? win.selectedProduct.display_name : ""
                        font.pixelSize: 18
                        font.bold: true
                        color: win.textPrimary
                        Layout.fillWidth: true
                    }
                    Button { text: "Close"; onClicked: win.selectedProduct = null }
                }

                ListView {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    spacing: 8
                    model: win.selectedProduct ? (win.selectedProduct.all_offers || []) : []
                    delegate: Rectangle {
                        width: ListView.view.width
                        height: 68
                        radius: 10
                        color: win.cardBg
                        border.color: win.rimCol
                        RowLayout {
                            anchors.fill: parent
                            anchors.margins: 12
                            ColumnLayout {
                                Layout.fillWidth: true
                                Label {
                                    text: (modelData.offer.key.provider || "") + "  (" + win.routeLabel(modelData.offer.route) + ")"
                                    font.bold: true
                                    color: win.textPrimary
                                }
                                Label {
                                    text: "v" + modelData.offer.version + " · " + modelData.offer.license + " · " + win.fmtBytes(modelData.offer.download_bytes)
                                    font.pixelSize: 11
                                    color: win.textMuted
                                }
                            }
                            Button {
                                enabled: modelData.offer.key.provider !== "fedora_base"
                                text: modelData.offer.key.provider === "fedora_base" ? "Installed" : "Install"
                                onClicked: {
                                    SoftwareBackend.installOffer(modelData.offer.key.provider, modelData.offer.key.upstream_id, modelData.offer.display_name)
                                    win.selectedProduct = null
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    // Explicit removal confirmation modal (I02)
    Rectangle {
        anchors.fill: parent
        color: "#80000000"
        visible: win.pendingRemoval !== null
        MouseArea { anchors.fill: parent; onClicked: win.pendingRemoval = null }

        Item {
            anchors.centerIn: parent
            width: 480
            height: remCol.implicitHeight + 40
            GlassSurface { anchors.fill: parent; cornerRadius: 16; variant: "regular"; darkMode: win.dark; backdropItem: bgLayer; shadowPreset: "popover" }
            MouseArea { anchors.fill: parent }

            ColumnLayout {
                id: remCol
                anchors.fill: parent
                anchors.margins: 20
                spacing: 12

                Label {
                    text: "Remove " + (win.pendingRemoval ? (win.pendingRemoval.name || win.pendingRemoval.id) : "") + "?"
                    font.pixelSize: 17
                    font.bold: true
                    color: win.textPrimary
                }
                Label {
                    text: "Choose an explicit action. Documents and saves are preserved unless you erase app data."
                    wrapMode: Text.WordWrap
                    color: win.textMuted
                    font.pixelSize: 12
                    Layout.fillWidth: true
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    Button {
                        text: "Remove Shortcut Only"
                        onClicked: {
                            SoftwareBackend.removeApp(win.pendingRemoval.id, "remove_shortcut", false)
                            win.pendingRemoval = null
                        }
                    }
                    Button {
                        text: "Uninstall App"
                        onClicked: {
                            SoftwareBackend.removeApp(win.pendingRemoval.id, "uninstall_provider", true)
                            win.pendingRemoval = null
                        }
                    }
                    Button {
                        text: "Cancel"
                        onClicked: win.pendingRemoval = null
                    }
                }
            }
        }
    }
}
