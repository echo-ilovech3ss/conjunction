import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ApplicationWindow {
    id: win
    visible: true
    width: 1080
    height: 700
    minimumWidth: 780
    minimumHeight: 520
    title: "Software"
    color: SoftwareBackend.isDark ? "#14161C" : "#F5F6FA"

    readonly property color cardBg: SoftwareBackend.isDark ? "#1E222B" : "#FFFFFF"
    readonly property color borderCol: SoftwareBackend.isDark ? "#2F3542" : "#DCE0E8"
    readonly property color textPrimary: SoftwareBackend.isDark ? "#F2F4F8" : "#1D222B"
    readonly property color textMuted: SoftwareBackend.isDark ? "#9CA3B2" : "#5F6775"
    readonly property color accent: "#007AFF"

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

    RowLayout {
        anchors.fill: parent
        spacing: 0

        // Sidebar
        Rectangle {
            Layout.preferredWidth: 210
            Layout.fillHeight: true
            color: SoftwareBackend.isDark ? "#181B22" : "#ECEEF3"

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 16
                spacing: 6

                Label {
                    text: "Software"
                    font.pixelSize: 20
                    font.bold: true
                    color: win.textPrimary
                    Layout.bottomMargin: 8
                }

                Repeater {
                    model: [
                        { id: "explore", label: "Explore" },
                        { id: "installed", label: "Installed" },
                        { id: "updates", label: "Activity & Updates" },
                        { id: "sources", label: "Sources & Compat" }
                    ]
                    Button {
                        Layout.fillWidth: true
                        text: modelData.label
                        flat: true
                        onClicked: SoftwareBackend.activeTab = modelData.id
                        background: Rectangle {
                            radius: 8
                            color: SoftwareBackend.activeTab === modelData.id ? win.accent : "transparent"
                        }
                        contentItem: Label {
                            text: parent.text
                            color: SoftwareBackend.activeTab === modelData.id ? "#FFFFFF" : win.textPrimary
                            font.pixelSize: 13
                            verticalAlignment: Text.AlignVCenter
                        }
                    }
                }

                Item { Layout.fillHeight: true }

                Label {
                    text: "No resident store process.\nExits completely on close."
                    font.pixelSize: 11
                    color: win.textMuted
                    wrapMode: Text.WordWrap
                }
            }
        }

        // Main content
        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 12

            RowLayout {
                Layout.fillWidth: true
                Layout.margins: 16
                Layout.bottomMargin: 0
                spacing: 10

                TextField {
                    Layout.fillWidth: true
                    placeholderText: "Search apps, games, CLI tools across all sources..."
                    visible: SoftwareBackend.activeTab === "explore"
                    text: SoftwareBackend.searchQuery
                    onTextChanged: SoftwareBackend.searchQuery = text
                    color: win.textPrimary
                    background: Rectangle {
                        radius: 8
                        color: win.cardBg
                        border.color: win.borderCol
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
                            onClicked: SoftwareBackend.activeCategory = modelData.id
                            background: Rectangle {
                                radius: 7
                                color: SoftwareBackend.activeCategory === modelData.id ? win.accent : win.cardBg
                                border.color: win.borderCol
                            }
                            contentItem: Label {
                                text: parent.text
                                color: SoftwareBackend.activeCategory === modelData.id ? "#FFFFFF" : win.textPrimary
                                font.pixelSize: 12
                            }
                        }
                    }
                }
            }

            Label {
                Layout.leftMargin: 16
                Layout.rightMargin: 16
                visible: SoftwareBackend.lastError.length > 0 || SoftwareBackend.lastMessage.length > 0
                text: SoftwareBackend.lastError.length > 0 ? SoftwareBackend.lastError : SoftwareBackend.lastMessage
                color: SoftwareBackend.lastError.length > 0 ? "#FF453A" : "#30D158"
                font.pixelSize: 12
            }

            // Explore view
            ListView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.leftMargin: 16
                Layout.rightMargin: 16
                Layout.bottomMargin: 16
                visible: SoftwareBackend.activeTab === "explore"
                spacing: 8
                clip: true
                model: SoftwareBackend.searchResults

                delegate: Rectangle {
                    width: ListView.view.width
                    height: 82
                    radius: 10
                    color: win.cardBg
                    border.color: win.borderCol

                    RowLayout {
                        anchors.fill: parent
                        anchors.margins: 12
                        spacing: 12

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            RowLayout {
                                spacing: 8
                                Label {
                                    text: modelData.display_name || ""
                                    font.pixelSize: 15
                                    font.bold: true
                                    color: win.textPrimary
                                }
                                Rectangle {
                                    radius: 5
                                    color: "#20007AFF"
                                    implicitWidth: badgeLbl.implicitWidth + 10
                                    implicitHeight: 18
                                    Label {
                                        id: badgeLbl
                                        anchors.centerIn: parent
                                        text: win.routeLabel(modelData.primary_offer.route)
                                        font.pixelSize: 10
                                        color: win.accent
                                    }
                                }
                            }
                            Label {
                                text: "Publisher: " + (modelData.publisher_id || "unknown")
                                      + " · Source: " + (modelData.primary_offer.key.provider || "")
                                      + " · License: " + (modelData.primary_offer.license || "")
                                      + (modelData.all_offers && modelData.all_offers.length > 1
                                         ? (" · " + modelData.all_offers.length + " sources") : "")
                                font.pixelSize: 11
                                color: win.textMuted
                            }
                        }

                        Button {
                            text: modelData.primary_offer.key.provider === "homebrew" ? "Copy CLI" : "Get"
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
                    height: 68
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
                            Label { text: (appObj.id || "") + " · " + (appObj.backend || ""); font.pixelSize: 11; color: win.textMuted }
                        }
                        Button {
                            text: "Open"
                            onClicked: SoftwareBackend.launchApp(appObj.id || "")
                        }
                        Button {
                            text: "Remove Shortcut"
                            onClicked: SoftwareBackend.removeApp(appObj.id || "", "remove_shortcut", false)
                        }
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
                    height: 64
                    radius: 10
                    color: win.cardBg
                    border.color: win.borderCol
                    RowLayout {
                        anchors.fill: parent
                        anchors.margins: 12
                        ColumnLayout {
                            Layout.fillWidth: true
                            Label { text: (modelData.job_id || "") + " · " + (modelData.phase || ""); font.bold: true; color: win.textPrimary }
                            Label { text: modelData.offer_key ? modelData.offer_key.upstream_id : ""; font.pixelSize: 11; color: win.textMuted }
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
                            radius: 10
                            color: win.cardBg
                            border.color: win.borderCol
                            ColumnLayout {
                                anchors.fill: parent
                                anchors.margins: 12
                                spacing: 2
                                Label { text: modelData.name + "  [" + modelData.route + "]"; font.bold: true; color: win.textPrimary }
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
                                var lines = ["Live Runtime Readiness:"]
                                if (c.android) lines.push("• Android (Waydroid): " + (c.android.eligible ? "Eligible" : "Needs setup — " + (c.android.blocking_reasons || []).join(", ")))
                                if (c.homebrew) lines.push("• Homebrew: " + (c.homebrew.safe_to_use ? "Ready" : c.homebrew.reason))
                                if (c.macos_local_guest) lines.push("• Local Apple Silicon macOS guest: Research only (use a paired eligible Mac for DMGs & macOS apps)")
                                lines.push("• Kernel-level apps (Windows .sys / ring-0 anti-cheat, macOS .kext / DriverKit): Unsupported in userspace compatibility layers.")
                                return lines.join("\n")
                            }
                        }
                    }
                }
            }
        }
    }
}
