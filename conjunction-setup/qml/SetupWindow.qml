import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Effects
import Conjunction.Design
import Conjunction.Controls as Controls

ApplicationWindow {
    id: root
    width: 840
    height: 620
    minimumWidth: 720
    minimumHeight: 540
    visible: true
    title: "Conjunction Setup Assistant"
    color: Theme.windowBackgroundColor

    function syncAppearance() {
        Appearance.setMode(Setup.appearanceMode === "dark" ? "dark" : "light");
        Appearance.setAccent(Setup.accentColor);
        Appearance.setReduceTransparency(Setup.reduceTransparency);
    }

    Component.onCompleted: syncAppearance()

    Connections {
        target: Setup
        function onPreferencesChanged() { root.syncAppearance(); }
    }

    readonly property var stepNames: ["Welcome", "Profile", "Experience", "Windows", "Customize", "Ready"]

    // Shared helper: subtle macOS selectable card frame
    component ChoiceCard: Rectangle {
        id: cardRoot
        property bool selected: false
        signal activated()

        radius: 14
        color: selected
            ? (Theme.isDark ? Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.16) : Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.10))
            : (cardHover.hovered ? Theme.controlFillHover : (Theme.isDark ? Qt.rgba(1, 1, 1, 0.05) : "#FFFFFF"))
        border.color: selected ? Theme.accent : Theme.separatorColor
        border.width: selected ? 2 : 1

        HoverHandler { id: cardHover }
        TapHandler { onTapped: cardRoot.activated() }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // 1. Minimalist Top Stepper Header
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 62
            color: Theme.isDark ? Qt.rgba(1, 1, 1, 0.02) : Qt.rgba(0, 0, 0, 0.02)

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 28
                anchors.rightMargin: 28
                spacing: 8

                Image {
                    source: "file:///usr/share/conjunction/assets/conjunction-topbar-mark.png"
                    Layout.preferredWidth: 22
                    Layout.preferredHeight: 22
                    fillMode: Image.PreserveAspectFit
                    smooth: true
                }

                Text {
                    text: "Setup Assistant"
                    font: Typography.headline
                    color: Theme.labelColor
                }

                Item { Layout.fillWidth: true }

                RowLayout {
                    spacing: 14
                    Repeater {
                        model: root.stepNames
                        delegate: Item {
                            required property string modelData
                            required property int index
                            implicitWidth: pillRow.implicitWidth
                            implicitHeight: 24

                            RowLayout {
                                id: pillRow
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: 6

                                Rectangle {
                                    width: 20
                                    height: 20
                                    radius: 10
                                    color: index === Setup.stepIndex
                                        ? Theme.accent
                                        : (index < Setup.stepIndex ? Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.25) : Theme.controlFill)
                                    border.width: 1
                                    border.color: index <= Setup.stepIndex ? Theme.accent : Theme.separatorColor

                                    Text {
                                        anchors.centerIn: parent
                                        text: index < Setup.stepIndex ? "✓" : String(index + 1)
                                        font.family: Typography.sansTextFamily
                                        font.pixelSize: 10
                                        font.weight: Font.Bold
                                        color: index === Setup.stepIndex ? "#FFFFFF" : (index < Setup.stepIndex ? Theme.accent : Theme.secondaryLabelColor)
                                    }
                                }

                                Text {
                                    visible: index === Setup.stepIndex
                                    text: modelData
                                    font: Typography.caption2
                                    color: Theme.labelColor
                                }
                            }

                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: Setup.stepIndex = index
                            }
                        }
                    }
                }
            }

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: 1
                color: Theme.separatorColor
            }
        }

        // 2. Step Content Pages
        StackLayout {
            id: stack
            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: Setup.stepIndex

            // ---- STEP 0: WELCOME ----
            Item {
                ColumnLayout {
                    anchors.centerIn: parent
                    width: Math.min(parent.width - 80, 620)
                    spacing: 18

                    Image {
                        Layout.alignment: Qt.AlignHCenter
                        Layout.preferredWidth: 96
                        Layout.preferredHeight: 96
                        source: "file:///usr/share/conjunction/assets/conjunction.png"
                        fillMode: Image.PreserveAspectFit
                        smooth: true
                        mipmap: true
                    }

                    Text {
                        Layout.alignment: Qt.AlignHCenter
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        text: "Welcome to Conjunction OS"
                        font: Typography.largeTitle
                        color: Theme.labelColor
                    }

                    Text {
                        Layout.alignment: Qt.AlignHCenter
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        text: "macOS design clarity · Linux freedom · Native Windows compatibility"
                        font: Typography.title3
                        color: Theme.secondaryLabelColor
                        wrapMode: Text.Wrap
                    }

                    // Theme preview cards right on Welcome
                    RowLayout {
                        Layout.alignment: Qt.AlignHCenter
                        Layout.topMargin: 8
                        spacing: 16

                        ChoiceCard {
                            Layout.preferredWidth: 230
                            Layout.preferredHeight: 132
                            selected: Setup.appearanceMode === "dark"
                            onActivated: {
                                Setup.appearanceMode = "dark";
                                Setup.wallpaperPreset = "obsidian-dunes";
                            }

                            ColumnLayout {
                                anchors.fill: parent
                                anchors.margins: 12
                                spacing: 8

                                Image {
                                    Layout.fillWidth: true
                                    Layout.fillHeight: true
                                    source: "file:///usr/share/wallpapers/Conjunction/conjunction-dark.jpg"
                                    fillMode: Image.PreserveAspectCrop
                                    smooth: true
                                }

                                RowLayout {
                                    Layout.fillWidth: true
                                    Text { text: "Obsidian Dark"; font: Typography.headline; color: Theme.labelColor; Layout.fillWidth: true }
                                    Text { visible: Setup.appearanceMode === "dark"; text: "Active"; font: Typography.caption2; color: Theme.accent }
                                }
                            }
                        }

                        ChoiceCard {
                            Layout.preferredWidth: 230
                            Layout.preferredHeight: 132
                            selected: Setup.appearanceMode === "light"
                            onActivated: {
                                Setup.appearanceMode = "light";
                                Setup.wallpaperPreset = "warm-dunes";
                            }

                            ColumnLayout {
                                anchors.fill: parent
                                anchors.margins: 12
                                spacing: 8

                                Image {
                                    Layout.fillWidth: true
                                    Layout.fillHeight: true
                                    source: "file:///usr/share/wallpapers/Conjunction/conjunction-light.jpg"
                                    fillMode: Image.PreserveAspectCrop
                                    smooth: true
                                }

                                RowLayout {
                                    Layout.fillWidth: true
                                    Text { text: "Warm Daylight"; font: Typography.headline; color: Theme.labelColor; Layout.fillWidth: true }
                                    Text { visible: Setup.appearanceMode === "light"; text: "Active"; font: Typography.caption2; color: Theme.accent }
                                }
                            }
                        }
                    }

                    Text {
                        Layout.alignment: Qt.AlignHCenter
                        Layout.topMargin: 8
                        text: "Created by Shreyas · github.com/echo-ilovech3ss/conjunction"
                        font: Typography.caption1
                        color: Theme.tertiaryLabelColor
                    }
                }
            }

            // ---- STEP 1: PROFILE & CUSTOM PICTURE ----
            Item {
                ColumnLayout {
                    anchors.centerIn: parent
                    width: Math.min(parent.width - 80, 620)
                    spacing: 18

                    Text {
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        text: "Your Profile & Picture"
                        font: Typography.title1
                        color: Theme.labelColor
                    }

                    Text {
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        text: "Appears on your SDDM Login Screen, System Settings, and local account."
                        font: Typography.body
                        color: Theme.secondaryLabelColor
                        wrapMode: Text.Wrap
                    }

                    // Live circular avatar preview
                    Rectangle {
                        Layout.alignment: Qt.AlignHCenter
                        width: 108
                        height: 108
                        radius: 54
                        gradient: Gradient {
                            GradientStop { position: 0.0; color: "#EBD7C0" }
                            GradientStop { position: 0.5; color: "#B89E84" }
                            GradientStop { position: 1.0; color: "#584C42" }
                        }

                        Rectangle {
                            anchors.fill: parent
                            anchors.margins: 3
                            radius: 51
                            gradient: Gradient {
                                GradientStop { position: 0.0; color: "#2D2927" }
                                GradientStop { position: 1.0; color: "#151312" }
                            }

                            Text {
                                visible: !Setup.hasAvatar
                                anchors.centerIn: parent
                                text: Setup.displayName.length > 0 ? Setup.displayName.charAt(0).toUpperCase() : "S"
                                font.family: Typography.sansDisplayFamily
                                font.pixelSize: 40
                                font.weight: Font.DemiBold
                                color: "#F6EFE6"
                            }

                            Image {
                                id: wizardAvatarImg
                                anchors.fill: parent
                                source: Setup.hasAvatar ? Setup.avatarSource : ""
                                fillMode: Image.PreserveAspectCrop
                                smooth: true
                                cache: false
                                visible: false
                            }

                            Rectangle {
                                id: wizardAvatarMask
                                anchors.fill: parent
                                radius: width / 2
                                visible: false
                                layer.enabled: true
                            }

                            MultiEffect {
                                anchors.fill: parent
                                source: wizardAvatarImg
                                maskEnabled: true
                                maskSource: wizardAvatarMask
                                visible: Setup.hasAvatar && wizardAvatarImg.status === Image.Ready
                            }
                        }
                    }

                    // Action buttons for photo upload
                    RowLayout {
                        Layout.alignment: Qt.AlignHCenter
                        spacing: 10

                        Controls.Button {
                            text: "Choose Custom Photo..."
                            isDefault: true
                            onClicked: Setup.pickAvatarFile()
                        }

                        Controls.Button {
                            text: "Use Monogram"
                            enabled: Setup.hasAvatar
                            onClicked: Setup.clearAvatar()
                        }
                    }

                    // Curated geometric presets
                    RowLayout {
                        Layout.alignment: Qt.AlignHCenter
                        spacing: 12

                        Repeater {
                            model: [
                                { "id": 0, "top": "#2A2420", "bot": "#0E0D0C", "ring": "#C99A63" },
                                { "id": 1, "top": "#D9B48F", "bot": "#6B4C32", "ring": "#FFF1DF" },
                                { "id": 2, "top": "#9E5338", "bot": "#351A13", "ring": "#E89B74" },
                                { "id": 3, "top": "#3A3D42", "bot": "#16181B", "ring": "#A0A6AF" },
                                { "id": 4, "top": "#4B6455", "bot": "#1C2821", "ring": "#8DB59A" },
                                { "id": 5, "top": "#7A2B36", "bot": "#2A0F14", "ring": "#D96A7A" }
                            ]
                            delegate: Rectangle {
                                required property var modelData
                                width: 42
                                height: 42
                                radius: 21
                                border.width: Setup.selectedPresetAvatar === String(modelData.id) ? 2.5 : 1
                                border.color: Setup.selectedPresetAvatar === String(modelData.id) ? Theme.accent : modelData.ring
                                gradient: Gradient {
                                    GradientStop { position: 0.0; color: modelData.top }
                                    GradientStop { position: 1.0; color: modelData.bot }
                                }
                                Text {
                                    anchors.centerIn: parent
                                    text: Setup.displayName.length > 0 ? Setup.displayName.charAt(0).toUpperCase() : "S"
                                    font.family: Typography.sansTextFamily
                                    font.pixelSize: 16
                                    font.weight: Font.DemiBold
                                    color: modelData.id === 1 ? "#1A1512" : "#F6EFE6"
                                }
                                TapHandler { onTapped: Setup.selectPresetAvatar(modelData.id) }
                            }
                        }
                    }

                    // Display name field
                    RowLayout {
                        Layout.alignment: Qt.AlignHCenter
                        Layout.preferredWidth: 340
                        spacing: 10
                        Text {
                            text: "Display Name"
                            font: Typography.headline
                            color: Theme.labelColor
                        }
                        Controls.TextField {
                            Layout.fillWidth: true
                            text: Setup.displayName
                            placeholderText: "Your Name"
                            onTextEdited: Setup.displayName = text
                        }
                    }
                }
            }

            // ---- STEP 2: EXPERIENCE MODE (SIMPLE vs ADVANCED) ----
            Item {
                ColumnLayout {
                    anchors.centerIn: parent
                    width: Math.min(parent.width - 80, 660)
                    spacing: 18

                    Text {
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        text: "Choose Your Experience"
                        font: Typography.title1
                        color: Theme.labelColor
                    }

                    Text {
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        text: "Do you want effortless macOS-style simplicity, or exposed power-user controls?"
                        font: Typography.body
                        color: Theme.secondaryLabelColor
                        wrapMode: Text.Wrap
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 16

                        ChoiceCard {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 240
                            selected: Setup.experienceLevel === "simple"
                            onActivated: Setup.experienceLevel = "simple"

                            ColumnLayout {
                                anchors.fill: parent
                                anchors.margins: 20
                                spacing: 10

                                RowLayout {
                                    Layout.fillWidth: true
                                    Text { text: "Simple User"; font: Typography.title2Bold; color: Theme.labelColor; Layout.fillWidth: true }
                                    Text { visible: Setup.experienceLevel === "simple"; text: "Selected"; font: Typography.caption2; color: Theme.accent }
                                }

                                Text {
                                    Layout.fillWidth: true
                                    text: "Zero setup friction. Designed to work right out of the box."
                                    font: Typography.callout
                                    color: Theme.secondaryLabelColor
                                    wrapMode: Text.Wrap
                                }

                                Rectangle { Layout.fillWidth: true; height: 1; color: Theme.separatorColor }

                                Text {
                                    Layout.fillWidth: true
                                    text: "• Automatic Windows .exe & .msi provisioning\n• Streamlined Control Center & macOS Dock\n• Curated safe defaults across audio, display & glass\n• Minimal background notifications"
                                    font: Typography.body
                                    color: Theme.labelColor
                                    wrapMode: Text.Wrap
                                }

                                Item { Layout.fillHeight: true }
                            }
                        }

                        ChoiceCard {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 240
                            selected: Setup.experienceLevel === "advanced"
                            onActivated: Setup.experienceLevel = "advanced"

                            ColumnLayout {
                                anchors.fill: parent
                                anchors.margins: 20
                                spacing: 10

                                RowLayout {
                                    Layout.fillWidth: true
                                    Text { text: "Advanced Power User"; font: Typography.title2Bold; color: Theme.labelColor; Layout.fillWidth: true }
                                    Text { visible: Setup.experienceLevel === "advanced"; text: "Selected"; font: Typography.caption2; color: Theme.accent }
                                }

                                Text {
                                    Layout.fillWidth: true
                                    text: "Full visibility & fine-grained tuning for developers and tinkerers."
                                    font: Typography.callout
                                    color: Theme.secondaryLabelColor
                                    wrapMode: Text.Wrap
                                }

                                Rectangle { Layout.fillWidth: true; height: 1; color: Theme.separatorColor }

                                Text {
                                    Layout.fillWidth: true
                                    text: "• Per-app Wine/DXVK/VKD3D & NTSYNC controls\n• Direct Terminal, bootc & Distrobox workflows\n• Full window chrome, transparency & Dock tuning\n• EFI Dual-Boot switcher & power utilities ready"
                                    font: Typography.body
                                    color: Theme.labelColor
                                    wrapMode: Text.Wrap
                                }

                                Item { Layout.fillHeight: true }
                            }
                        }
                    }
                }
            }

            // ---- STEP 3: WINDOWS COMPATIBILITY DEPTH ----
            Item {
                ColumnLayout {
                    anchors.centerIn: parent
                    width: Math.min(parent.width - 72, 700)
                    spacing: 14

                    Text {
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        text: "Windows Compatibility Layer"
                        font: Typography.title1
                        color: Theme.labelColor
                    }

                    Text {
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        text: "How deep should Conjunction configure Wine, NTSYNC, DXVK, and Direct3D 12?"
                        font: Typography.body
                        color: Theme.secondaryLabelColor
                        wrapMode: Text.Wrap
                    }

                    GridLayout {
                        Layout.fillWidth: true
                        columns: 2
                        rowSpacing: 12
                        columnSpacing: 12

                        Repeater {
                            model: [
                                {
                                    "id": "minimal",
                                    "title": "On-Demand Only",
                                    "badge": "Lean",
                                    "desc": "Keep disk footprint minimal. Initialize the Windows prefix only the first time you double-click a .exe or .msi."
                                },
                                {
                                    "id": "essential",
                                    "title": "Essential Apps & Tools",
                                    "badge": "Lightweight",
                                    "desc": "Provisions Windows 11 environment, ClearType metric fonts, and KWin glass borders for installers and utilities."
                                },
                                {
                                    "id": "gaming",
                                    "title": "Gaming & DirectX Pro",
                                    "badge": "Recommended",
                                    "desc": "Enables kernel NTSYNC, DXVK (DX9-11), VKD3D-Proton (DX12 -> Vulkan), GameMode & Steam/Proton readiness."
                                },
                                {
                                    "id": "workstation",
                                    "title": "Full Workstation",
                                    "badge": "Maximum",
                                    "desc": "Everything in Gaming Pro plus Windows .app bundle packager, .lnk Quick Look inspector, and CoreFonts pre-staged."
                                }
                            ]
                            delegate: ChoiceCard {
                                required property var modelData
                                Layout.fillWidth: true
                                Layout.preferredHeight: 122
                                selected: Setup.windowsCompatDepth === modelData.id
                                onActivated: Setup.windowsCompatDepth = modelData.id

                                ColumnLayout {
                                    anchors.fill: parent
                                    anchors.margins: 16
                                    spacing: 6

                                    RowLayout {
                                        Layout.fillWidth: true
                                        Text { text: modelData.title; font: Typography.headlineBold; color: Theme.labelColor; Layout.fillWidth: true; elide: Text.ElideRight }
                                        Rectangle {
                                            radius: 6
                                            color: Setup.windowsCompatDepth === modelData.id ? Theme.accent : Theme.controlFill
                                            implicitWidth: bTxt.implicitWidth + 12
                                            implicitHeight: 20
                                            Text {
                                                id: bTxt
                                                anchors.centerIn: parent
                                                text: modelData.badge
                                                font: Typography.caption2
                                                color: Setup.windowsCompatDepth === modelData.id ? "#FFFFFF" : Theme.secondaryLabelColor
                                            }
                                        }
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true
                                        text: modelData.desc
                                        font: Typography.callout
                                        color: Theme.secondaryLabelColor
                                        wrapMode: Text.Wrap
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // ---- STEP 4: CUSTOMIZE LOOK & FEEL (LIVE DESKTOP PREVIEW) ----
            ScrollView {
                clip: true
                contentWidth: availableWidth

                ColumnLayout {
                    width: Math.min(parent.width - 72, 680)
                    anchors.horizontalCenter: parent.horizontalCenter
                    spacing: 10

                    Item { height: 2 }

                    Text {
                        Layout.fillWidth: true
                        text: "Customize Everything"
                        font: Typography.title2Bold
                        color: Theme.labelColor
                    }

                    Text {
                        Layout.fillWidth: true
                        text: "Every choice updates the desktop live behind this window. You can change these anytime in System Settings."
                        font: Typography.caption1
                        color: Theme.secondaryLabelColor
                        wrapMode: Text.Wrap
                    }

                    // Wallpaper picker card
                    Rectangle {
                        Layout.fillWidth: true
                        radius: 12
                        color: Theme.isDark ? Qt.rgba(1, 1, 1, 0.05) : "#FFFFFF"
                        border.color: Theme.separatorColor
                        border.width: 1
                        implicitHeight: wpCol.implicitHeight + 18

                        ColumnLayout {
                            id: wpCol
                            anchors.fill: parent
                            anchors.margins: 10
                            spacing: 8

                            RowLayout {
                                Layout.fillWidth: true
                                Text { text: "Wallpaper"; font: Typography.headline; color: Theme.labelColor; Layout.fillWidth: true }
                                Controls.Button {
                                    sizeClass: "compact"
                                    text: "Choose Image..."
                                    onClicked: Setup.pickCustomWallpaper()
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 10

                                Repeater {
                                    model: [
                                        { "id": "obsidian-dunes", "name": "Obsidian Dunes", "img": "file:///usr/share/wallpapers/Conjunction/conjunction-dark.jpg" },
                                        { "id": "warm-dunes", "name": "Warm Dunes", "img": "file:///usr/share/wallpapers/Conjunction/conjunction-light.jpg" },
                                        { "id": "custom", "name": Setup.customWallpaperPath.length > 0 ? "Custom Photo" : "Custom...", "img": Setup.customWallpaperPath.length > 0 ? ("file://" + Setup.customWallpaperPath) : "" }
                                    ]
                                    delegate: ChoiceCard {
                                        required property var modelData
                                        Layout.fillWidth: true
                                        Layout.preferredHeight: 74
                                        selected: Setup.wallpaperPreset === modelData.id
                                        onActivated: {
                                            if (modelData.id === "custom" && Setup.customWallpaperPath.length === 0) {
                                                Setup.pickCustomWallpaper();
                                            } else {
                                                Setup.wallpaperPreset = modelData.id;
                                            }
                                        }

                                        ColumnLayout {
                                            anchors.fill: parent
                                            anchors.margins: 6
                                            spacing: 4
                                            Image {
                                                Layout.fillWidth: true
                                                Layout.fillHeight: true
                                                source: modelData.img
                                                fillMode: Image.PreserveAspectCrop
                                                visible: modelData.img.length > 0
                                            }
                                            Rectangle {
                                                Layout.fillWidth: true
                                                Layout.fillHeight: true
                                                radius: 6
                                                color: Theme.controlFill
                                                visible: modelData.img.length === 0
                                                Text { anchors.centerIn: parent; text: "+ Add Photo"; font: Typography.caption1; color: Theme.secondaryLabelColor }
                                            }
                                            Text {
                                                Layout.alignment: Qt.AlignHCenter
                                                text: modelData.name
                                                font: Typography.caption1
                                                color: Theme.labelColor
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }

                    // Accent + Mode card
                    Rectangle {
                        Layout.fillWidth: true
                        radius: 12
                        color: Theme.isDark ? Qt.rgba(1, 1, 1, 0.05) : "#FFFFFF"
                        border.color: Theme.separatorColor
                        border.width: 1
                        implicitHeight: accentRow.implicitHeight + 18

                        RowLayout {
                            id: accentRow
                            anchors.fill: parent
                            anchors.margins: 10
                            spacing: 12

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2
                                Text { text: "Accent Tint"; font: Typography.headline; color: Theme.labelColor }
                                Text { text: "Active buttons, highlights & controls"; font: Typography.caption1; color: Theme.secondaryLabelColor }
                            }

                            RowLayout {
                                spacing: 8
                                Repeater {
                                    model: [
                                        { "id": "amber",    "hex": "#E08E2B" },
                                        { "id": "blue",     "hex": "#007AFF" },
                                        { "id": "teal",     "hex": "#00C3D0" },
                                        { "id": "green",    "hex": "#34C759" },
                                        { "id": "purple",   "hex": "#CB30E0" },
                                        { "id": "pink",     "hex": "#FF2D55" },
                                        { "id": "graphite", "hex": "#8E8E93" }
                                    ]
                                    delegate: Rectangle {
                                        required property var modelData
                                        width: 24; height: 24; radius: 12
                                        color: modelData.hex
                                        border.width: Setup.accentColor === modelData.id ? 2 : 0
                                        border.color: Theme.labelColor
                                        Rectangle {
                                            visible: Setup.accentColor === modelData.id
                                            anchors.centerIn: parent; width: 7; height: 7; radius: 3.5; color: "#FFFFFF"
                                        }
                                        TapHandler { onTapped: Setup.accentColor = modelData.id }
                                    }
                                }
                            }
                        }
                    }

                    // Dock & Chrome Toggles
                    Rectangle {
                        Layout.fillWidth: true
                        radius: 12
                        color: Theme.isDark ? Qt.rgba(1, 1, 1, 0.05) : "#FFFFFF"
                        border.color: Theme.separatorColor
                        border.width: 1
                        implicitHeight: dockCfgCol.implicitHeight + 18

                        ColumnLayout {
                            id: dockCfgCol
                            anchors.fill: parent
                            anchors.margins: 10
                            spacing: 7

                            RowLayout {
                                Layout.fillWidth: true
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    Text { text: "Dock Icon Size (" + Setup.dockSize + " px)"; font: Typography.headline; color: Theme.labelColor }
                                    Text { text: "Scale floating dock height and icon tile size"; font: Typography.caption1; color: Theme.secondaryLabelColor }
                                }
                                Controls.Slider {
                                    Layout.preferredWidth: 180
                                    from: 36; to: 76; stepSize: 2
                                    value: Setup.dockSize
                                    onMoved: Setup.dockSize = Math.round(value)
                                }
                            }

                            Rectangle { Layout.fillWidth: true; height: 1; color: Theme.separatorColor }

                            RowLayout {
                                Layout.fillWidth: true
                                Text { text: "Dock Magnification"; font: Typography.body; color: Theme.labelColor; Layout.fillWidth: true }
                                Controls.Switch { checked: Setup.dockMagnification; onToggled: Setup.dockMagnification = checked }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                Text { text: "Auto-Hide Dock"; font: Typography.body; color: Theme.labelColor; Layout.fillWidth: true }
                                Controls.Switch { checked: Setup.dockAutoHide; onToggled: Setup.dockAutoHide = checked }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                Text { text: "Reduce Glass Transparency"; font: Typography.body; color: Theme.labelColor; Layout.fillWidth: true }
                                Controls.Switch { checked: Setup.reduceTransparency; onToggled: Setup.reduceTransparency = checked }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                Text { text: "Windows Dual-Boot Switcher in System Menu"; font: Typography.body; color: Theme.labelColor; Layout.fillWidth: true }
                                Controls.Switch { checked: Setup.dualBootWindowsHelper; onToggled: Setup.dualBootWindowsHelper = checked }
                            }
                        }
                    }

                    Item { height: 2 }
                }
            }

            // ---- STEP 5: READY SUMMARY ----
            Item {
                ColumnLayout {
                    anchors.centerIn: parent
                    width: Math.min(parent.width - 80, 560)
                    spacing: 16

                    Image {
                        Layout.alignment: Qt.AlignHCenter
                        Layout.preferredWidth: 68
                        Layout.preferredHeight: 68
                        source: "file:///usr/share/conjunction/assets/conjunction.png"
                        fillMode: Image.PreserveAspectFit
                        smooth: true
                    }

                    Text {
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        text: "Ready, " + Setup.displayName + "."
                        font: Typography.title1
                        color: Theme.labelColor
                    }

                    Text {
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        text: "Your preferences will be saved immediately. Open System Settings -> General -> About anytime to revisit Setup Assistant."
                        font: Typography.body
                        color: Theme.secondaryLabelColor
                        wrapMode: Text.Wrap
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        radius: 12
                        color: Theme.isDark ? Qt.rgba(1, 1, 1, 0.05) : "#FFFFFF"
                        border.color: Theme.separatorColor
                        border.width: 1
                        implicitHeight: summaryCol.implicitHeight + 24

                        ColumnLayout {
                            id: summaryCol
                            anchors.fill: parent
                            anchors.margins: 16
                            spacing: 8

                            RowLayout {
                                Layout.fillWidth: true
                                Text { text: "Account"; font: Typography.callout; color: Theme.secondaryLabelColor; Layout.preferredWidth: 160 }
                                Text { text: Setup.displayName + " (@" + Setup.userName + ")"; font: Typography.headline; color: Theme.labelColor; Layout.fillWidth: true; elide: Text.ElideRight }
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                Text { text: "Experience Mode"; font: Typography.callout; color: Theme.secondaryLabelColor; Layout.preferredWidth: 160 }
                                Text { text: Setup.experienceLevel === "advanced" ? "Advanced Power User" : "Simple (Streamlined macOS)"; font: Typography.headline; color: Theme.labelColor; Layout.fillWidth: true }
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                Text { text: "Windows Compat"; font: Typography.callout; color: Theme.secondaryLabelColor; Layout.preferredWidth: 160 }
                                Text { text: Setup.windowsCompatDepth.toUpperCase(); font: Typography.headline; color: Theme.labelColor; Layout.fillWidth: true }
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                Text { text: "Appearance"; font: Typography.callout; color: Theme.secondaryLabelColor; Layout.preferredWidth: 160 }
                                Text { text: (Setup.appearanceMode === "dark" ? "Obsidian Dark" : "Warm Light") + " · Accent: " + Setup.accentColor; font: Typography.headline; color: Theme.labelColor; Layout.fillWidth: true }
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                Text { text: "Dock"; font: Typography.callout; color: Theme.secondaryLabelColor; Layout.preferredWidth: 160 }
                                Text { text: Setup.dockSize + " px" + (Setup.dockMagnification ? " · Magnified" : "") + (Setup.dockAutoHide ? " · Auto-Hide" : ""); font: Typography.headline; color: Theme.labelColor; Layout.fillWidth: true }
                            }
                        }
                    }
                }
            }
        }

        // 3. Clean Footer Action Bar
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 64
            color: Theme.isDark ? Qt.rgba(1, 1, 1, 0.02) : Qt.rgba(0, 0, 0, 0.02)

            Rectangle {
                anchors.top: parent.top
                anchors.left: parent.left
                anchors.right: parent.right
                height: 1
                color: Theme.separatorColor
            }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 28
                anchors.rightMargin: 28
                spacing: 12

                Controls.Button {
                    visible: Setup.stepIndex === 0
                    text: "Configure Later"
                    onClicked: Setup.skipSetup()
                }

                Controls.Button {
                    visible: Setup.stepIndex > 0
                    text: "Back"
                    onClicked: Setup.stepIndex = Setup.stepIndex - 1
                }

                Text {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignCenter
                    text: Setup.statusMessage
                    font: Typography.caption1
                    color: Theme.secondaryLabelColor
                    elide: Text.ElideRight
                }

                Controls.Button {
                    visible: Setup.stepIndex < 5
                    text: "Continue"
                    isDefault: true
                    onClicked: Setup.stepIndex = Setup.stepIndex + 1
                }

                Controls.Button {
                    visible: Setup.stepIndex === 5
                    text: Setup.applying ? "Applying..." : "Start Using Conjunction OS"
                    isDefault: true
                    enabled: !Setup.applying
                    onClicked: Setup.applyAndFinish()
                }
            }
        }
    }
}
