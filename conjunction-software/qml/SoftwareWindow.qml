import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ApplicationWindow {
    id: win
    visible: true
    width: 1080
    height: 640
    minimumWidth: 820
    minimumHeight: 500
    title: "Software"
    color: SoftwareBackend.isDark ? "#12151C" : "#F3F5F9"

    property var selectedProduct: null
    property var pendingRemoval: null

    readonly property color sidebarBg: SoftwareBackend.isDark ? "#181C25" : "#E9ECF2"
    readonly property color cardBg: SoftwareBackend.isDark ? "#1E232E" : "#FFFFFF"
    readonly property color cardHover: SoftwareBackend.isDark ? "#252B38" : "#F7F9FC"
    readonly property color borderCol: SoftwareBackend.isDark ? "#2E3545" : "#D6DCE6"
    readonly property color textPrimary: SoftwareBackend.isDark ? "#F3F5FA" : "#1A202B"
    readonly property color textMuted: SoftwareBackend.isDark ? "#9CA5B7" : "#5D6677"
    readonly property color accent: "#007AFF"
    readonly property color okCol: "#30D158"
    readonly property color warnCol: "#FF9F0A"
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

    RowLayout {
        anchors.fill: parent
        spacing: 0

        // macOS-style sidebar
        Rectangle {
            Layout.preferredWidth: 224
            Layout.fillHeight: true
            color: win.sidebarBg

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 16
                spacing: 6

                Label {
                    text: "Software"
                    font.pixelSize: 21
                    font.bold: true
                    color: win.textPrimary
                    Layout.bottomMargin: 10
                }

                Repeater {
                    model: [
                        { id: "explore", label: "Explore" },
                        { id: "installed", label: "Installed" },
                        { id: "updates", label: "Activity & Jobs" },
                        { id: "sources", label: "Sources & Compat" }
                    ]
                    Button {
                        Layout.fillWidth: true
                        height: 36
                        text: modelData.label
                        onClicked: SoftwareBackend.activeTab = modelData.id
                        background: Rectangle {
                            radius: 8
                            color: SoftwareBackend.activeTab === modelData.id ? win.accent : (parent.hovered ? win.cardHover : "transparent")
                        }
                        contentItem: Label {
                            leftPadding: 10
                            text: parent.text
                            color: SoftwareBackend.activeTab === modelData.id ? "#FFFFFF" : win.textPrimary
                            font.pixelSize: 13
                            font.weight: SoftwareBackend.activeTab === modelData.id ? Font.DemiBold : Font.Normal
                            verticalAlignment: Text.AlignVCenter
                        }
                    }
                }

                Item { Layout.fillHeight: true }

                Button {
                    Layout.fillWidth: true
                    text: SoftwareBackend.busy ? "Refreshing..." : "Refresh Catalog"
                    enabled: !SoftwareBackend.busy
                    onClicked: SoftwareBackend.rebuildLocalCatalog()
                    background: Rectangle {
                        radius: 8
                        color: win.cardBg
                        border.color: win.borderCol
                    }
                    contentItem: Label {
                        text: parent.text
                        color: win.textPrimary
                        font.pixelSize: 12
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                }

                Label {
                    text: SoftwareBackend.totalResults + " verified products\nExits cleanly on close."
                    font.pixelSize: 11
                    color: win.textMuted
                    wrapMode: Text.WordWrap
                    Layout.topMargin: 6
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
                Layout.margins: 18
                Layout.bottomMargin: 0
                spacing: 10

                TextField {
                    id: searchInput
                    Layout.fillWidth: true
                    height: 36
                    placeholderText: "Search apps, games, CLI tools (Ctrl+F)..."
                    visible: SoftwareBackend.activeTab === "explore"
                    text: SoftwareBackend.searchQuery
                    onTextChanged: SoftwareBackend.searchQuery = text
                    color: win.textPrimary
                    placeholderTextColor: win.textMuted
                    leftPadding: 12
                    background: Rectangle {
                        radius: 9
                        color: win.cardBg
                        border.color: searchInput.activeFocus ? win.accent : win.borderCol
                        border.width: searchInput.activeFocus ? 2 : 1
                    }
                }

                Row {
                    visible: SoftwareBackend.activeTab === "explore"
                    spacing: 4
                    Repeater {
                        model: [
                            { id: "all", label: "All" },
                            { id: "apps", label: "Apps" },
                            { id: "games", label: "Games" },
                            { id: "cli", label: "CLI" }
                        ]
                        Button {
                            text: modelData.label
                            height: 34
                            onClicked: SoftwareBackend.activeCategory = modelData.id
                            background: Rectangle {
                                radius: 8
                                color: SoftwareBackend.activeCategory === modelData.id ? win.accent : win.cardBg
                                border.color: win.borderCol
                            }
                            contentItem: Label {
                                leftPadding: 10
                                rightPadding: 10
                                text: parent.text
                                color: SoftwareBackend.activeCategory === modelData.id ? "#FFFFFF" : win.textPrimary
                                font.pixelSize: 12
                                verticalAlignment: Text.AlignVCenter
                            }
                        }
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.leftMargin: 18
                Layout.rightMargin: 18
                visible: SoftwareBackend.lastError.length > 0 || SoftwareBackend.lastMessage.length > 0
                implicitHeight: statusLbl.implicitHeight + 14
                radius: 8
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

            // Explore view
            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: SoftwareBackend.activeTab === "explore"

                ListView {
                    anchors.fill: parent
                    anchors.leftMargin: 18
                    anchors.rightMargin: 18
                    anchors.bottomMargin: 18
                    spacing: 8
                    clip: true
                    visible: count > 0
                    model: SoftwareBackend.searchResults

                    delegate: Rectangle {
                        width: ListView.view.width
                        height: 86
                        radius: 11
                        color: cardMouse.containsMouse ? win.cardHover : win.cardBg
                        border.color: win.borderCol

                        MouseArea {
                            id: cardMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: win.selectedProduct = modelData
                        }

                        RowLayout {
                            anchors.fill: parent
                            anchors.margins: 14
                            spacing: 12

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
                                        color: "#22007AFF"
                                        implicitWidth: badgeLbl.implicitWidth + 12
                                        implicitHeight: 20
                                        Label {
                                            id: badgeLbl
                                            anchors.centerIn: parent
                                            text: win.routeLabel(modelData.primary_offer.route)
                                            font.pixelSize: 10
                                            font.bold: true
                                            color: win.accent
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
                                onClicked: win.selectedProduct = modelData
                            }

                            Button {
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
                Layout.margins: 18
                visible: SoftwareBackend.activeTab === "installed"
                spacing: 8
                clip: true
                model: SoftwareBackend.installedApps

                delegate: Rectangle {
                    width: ListView.view.width
                    height: 70
                    radius: 10
                    color: win.cardBg
                    border.color: win.borderCol
                    property var appObj: modelData.Active || modelData

                    RowLayout {
                        anchors.fill: parent
                        anchors.margins: 12
                        ColumnLayout {
                            Layout.fillWidth: true
                            Label { text: appObj.name || appObj.id || "App"; font.bold: true; color: win.textPrimary }
                            Label { text: (appObj.id || "") + "  ·  " + (appObj.backend || ""); font.pixelSize: 11; color: win.textMuted }
                        }
                        Button {
                            text: "Open"
                            onClicked: SoftwareBackend.launchApp(appObj.id || "")
                        }
                        Button {
                            text: "Remove..."
                            onClicked: win.pendingRemoval = appObj
                        }
                    }
                }
            }

            // Activity & Jobs view
            ListView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.margins: 18
                visible: SoftwareBackend.activeTab === "updates"
                spacing: 8
                clip: true
                model: SoftwareBackend.activeJobs

                delegate: Rectangle {
                    width: ListView.view.width
                    height: 72
                    radius: 10
                    color: win.cardBg
                    border.color: win.borderCol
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
                Layout.margins: 18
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
                            radius: 10
                            color: win.cardBg
                            border.color: win.borderCol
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
                        radius: 10
                        color: win.cardBg
                        border.color: win.borderCol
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

        Rectangle {
            anchors.centerIn: parent
            width: Math.min(win.width - 80, 620)
            height: Math.min(win.height - 80, 440)
            radius: 14
            color: win.cardBg
            border.color: win.borderCol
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
                        radius: 9
                        color: win.sidebarBg
                        border.color: win.borderCol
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
                                text: "Install"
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

    // Separate Unlink vs Uninstall vs Erase confirmation modal (I02)
    Rectangle {
        anchors.fill: parent
        color: "#80000000"
        visible: win.pendingRemoval !== null
        MouseArea { anchors.fill: parent; onClicked: win.pendingRemoval = null }

        Rectangle {
            anchors.centerIn: parent
            width: 480
            implicitHeight: remCol.implicitHeight + 40
            radius: 14
            color: win.cardBg
            border.color: win.borderCol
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
