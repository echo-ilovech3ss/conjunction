import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Effects

Item {
    id: root
    width: 1440
    height: 900

    property int userIndex: Math.max(0, userModel ? userModel.lastIndex : 0)
    property int sessionIndex: Math.max(0, sessionModel ? sessionModel.lastIndex : 0)
    property bool authenticating: false
    property string errorText: ""
    property bool capsOn: typeof keyboard !== "undefined" && keyboard ? keyboard.capsLock : false

    readonly property string currentUserName: {
        if (!userModel || userModel.count === 0) return "tester";
        var idx = userModel.index(userIndex, 0);
        return userModel.data(idx, Qt.UserRole + 1) || userModel.data(idx, Qt.DisplayRole) || "tester";
    }
    readonly property string currentDisplayName: {
        if (!userModel || userModel.count === 0) return "Conjunction User";
        var idx = userModel.index(userIndex, 0);
        var realName = userModel.data(idx, Qt.UserRole + 2);
        return (realName && String(realName).length > 0) ? String(realName) : currentUserName;
    }
    readonly property string currentSessionName: {
        if (!sessionModel || sessionModel.count === 0) return "Conjunction";
        var idx = sessionModel.index(sessionIndex, 0);
        return sessionModel.data(idx, Qt.DisplayRole) || "Conjunction";
    }

    // 1. Full-bleed Obsidian Dunes wallpaper with subtle entrance settle + soft focus blur
    Rectangle {
        anchors.fill: parent
        color: "#08080A"
    }

    Image {
        id: bgImage
        anchors.fill: parent
        source: (typeof config !== "undefined" && config.background)
            ? ("file://" + config.background)
            : "file:///usr/share/wallpapers/Conjunction/conjunction-dark.jpg"
        fillMode: Image.PreserveAspectCrop
        smooth: true
        mipmap: true
        scale: 1.03
        Component.onCompleted: bgSettle.start()
        NumberAnimation on scale {
            id: bgSettle
            running: false
            from: 1.035
            to: 1.0
            duration: 900
            easing.type: Easing.OutCubic
        }
    }

    // Subtle frosted blur layer activated gently when user begins typing
    MultiEffect {
        anchors.fill: bgImage
        source: bgImage
        blurEnabled: true
        blur: passwordInput.text.length > 0 ? 0.32 : 0.08
        blurMax: 32
        Behavior on blur { NumberAnimation { duration: 280; easing.type: Easing.OutCubic } }
    }

    // Subtle atmospheric scrims for guaranteed WCAG AAA typography legibility
    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            GradientStop { position: 0.00; color: Qt.rgba(0.02, 0.02, 0.03, 0.36) }
            GradientStop { position: 0.35; color: Qt.rgba(0.02, 0.02, 0.03, 0.08) }
            GradientStop { position: 0.72; color: Qt.rgba(0.02, 0.02, 0.03, 0.24) }
            GradientStop { position: 1.00; color: Qt.rgba(0.02, 0.02, 0.03, 0.58) }
        }
    }

    // 2. Top macOS-inspired translucent status strip with Conjunction branding & session picker
    RowLayout {
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.topMargin: 12
        anchors.leftMargin: 22
        anchors.rightMargin: 22
        spacing: 12

        RowLayout {
            spacing: 8
            Image {
                source: "file:///usr/share/conjunction/assets/conjunction-topbar-mark.png"
                Layout.preferredWidth: 18
                Layout.preferredHeight: 18
                fillMode: Image.PreserveAspectFit
                smooth: true
            }
            Text {
                text: "Conjunction"
                color: Qt.rgba(0.96, 0.94, 0.92, 0.88)
                font.family: "Inter"
                font.pixelSize: 13
                font.weight: Font.DemiBold
            }
        }

        Item { Layout.fillWidth: true }

        // Interactive Session Switcher Pill (Conjunction / Plasma)
        Rectangle {
            id: sessionPill
            Layout.preferredHeight: 26
            Layout.preferredWidth: sessionRow.implicitWidth + 22
            radius: 13
            color: sessionMouse.containsMouse ? Qt.rgba(1, 0.97, 0.94, 0.18) : Qt.rgba(1, 0.97, 0.94, 0.10)
            border.width: 1
            border.color: Qt.rgba(1, 0.97, 0.94, 0.18)
            Behavior on color { ColorAnimation { duration: 120 } }

            RowLayout {
                id: sessionRow
                anchors.centerIn: parent
                spacing: 6
                Rectangle {
                    width: 6; height: 6; radius: 3
                    color: "#DFB88C"
                }
                Text {
                    text: root.currentSessionName + " ▾"
                    color: Qt.rgba(0.97, 0.96, 0.94, 0.92)
                    font.family: "Inter"
                    font.pixelSize: 12
                    font.weight: Font.Medium
                }
            }
            MouseArea {
                id: sessionMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: {
                    if (sessionModel && sessionModel.count > 1) {
                        root.sessionIndex = (root.sessionIndex + 1) % sessionModel.count;
                    }
                }
            }
        }

        // Hostname label
        Text {
            text: (typeof sddm !== "undefined" && sddm.hostName) ? sddm.hostName : "conjunction"
            color: Qt.rgba(0.95, 0.93, 0.90, 0.65)
            font.family: "Inter"
            font.pixelSize: 12
            font.weight: Font.Medium
        }
    }

    // 3. Upper-Third Giant macOS Lock Screen Date & Clock
    ColumnLayout {
        anchors.top: parent.top
        anchors.topMargin: Math.round(parent.height * 0.115)
        anchors.horizontalCenter: parent.horizontalCenter
        spacing: 2

        Text {
            id: dateLabel
            Layout.alignment: Qt.AlignHCenter
            text: Qt.formatDate(new Date(), "dddd, MMMM d")
            color: Qt.rgba(0.96, 0.94, 0.91, 0.88)
            font.family: "Inter"
            font.pixelSize: 22
            font.weight: Font.DemiBold
            style: Text.Normal
        }

        Text {
            id: clockLabel
            Layout.alignment: Qt.AlignHCenter
            text: Qt.formatTime(new Date(), "h:mm")
            color: Qt.rgba(0.99, 0.97, 0.95, 0.94)
            font.family: "Inter"
            font.pixelSize: 102
            font.weight: Font.DemiBold
            font.letterSpacing: -3.2
        }

        Timer {
            interval: 1000
            running: true
            repeat: true
            onTriggered: {
                var now = new Date();
                clockLabel.text = Qt.formatTime(now, "h:mm");
                dateLabel.text = Qt.formatDate(now, "dddd, MMMM d");
            }
        }
    }

    // 4. Lower-Third macOS User Avatar & Liquid Glass Pill Password Entry
    ColumnLayout {
        id: loginCluster
        anchors.bottom: parent.bottom
        anchors.bottomMargin: Math.round(parent.height * 0.145)
        anchors.horizontalCenter: parent.horizontalCenter
        spacing: 14

        // Circular User Avatar with brushed platinum-champagne ring
        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            spacing: 18

            // Previous user button (only when >1 user)
            Rectangle {
                visible: userModel && userModel.count > 1
                width: 28; height: 28; radius: 14
                color: prevMa.containsMouse ? Qt.rgba(1, 1, 1, 0.22) : Qt.rgba(1, 1, 1, 0.10)
                Text { anchors.centerIn: parent; text: "‹"; color: "#F5F2EE"; font.pixelSize: 16 }
                MouseArea {
                    id: prevMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    onClicked: root.userIndex = (root.userIndex - 1 + userModel.count) % userModel.count
                }
            }

            Rectangle {
                width: 86
                height: 86
                radius: 43
                gradient: Gradient {
                    GradientStop { position: 0.0; color: "#EBD7C0" }
                    GradientStop { position: 0.5; color: "#B89E84" }
                    GradientStop { position: 1.0; color: "#584C42" }
                }

                Rectangle {
                    anchors.fill: parent
                    anchors.margins: 2.5
                    radius: 41
                    gradient: Gradient {
                        GradientStop { position: 0.0; color: "#2D2927" }
                        GradientStop { position: 1.0; color: "#151312" }
                    }

                    Text {
                        anchors.centerIn: parent
                        text: root.currentDisplayName.charAt(0).toUpperCase()
                        color: "#F6EFE6"
                        font.family: "Inter"
                        font.pixelSize: 34
                        font.weight: Font.DemiBold
                    }
                }
            }

            // Next user button (only when >1 user)
            Rectangle {
                visible: userModel && userModel.count > 1
                width: 28; height: 28; radius: 14
                color: nextMa.containsMouse ? Qt.rgba(1, 1, 1, 0.22) : Qt.rgba(1, 1, 1, 0.10)
                Text { anchors.centerIn: parent; text: "›"; color: "#F5F2EE"; font.pixelSize: 16 }
                MouseArea {
                    id: nextMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    onClicked: root.userIndex = (root.userIndex + 1) % userModel.count
                }
            }
        }

        // User Display Name
        Text {
            Layout.alignment: Qt.AlignHCenter
            text: root.currentDisplayName
            color: "#FAF7F2"
            font.family: "Inter"
            font.pixelSize: 20
            font.weight: Font.DemiBold
        }

        // Frosted Liquid Glass Pill Password Field with spring-shake error feedback
        Item {
            Layout.alignment: Qt.AlignHCenter
            width: 264
            height: 40

            Rectangle {
                id: passwordPill
                width: parent.width
                height: parent.height
                radius: 20
                color: Qt.rgba(0.14, 0.13, 0.13, 0.62)
                border.width: 1
                border.color: passwordInput.activeFocus
                    ? Qt.rgba(0.96, 0.88, 0.78, 0.42)
                    : Qt.rgba(1.0, 0.98, 0.95, 0.20)

                // Top specular glass highlight
                Rectangle {
                    anchors.top: parent.top
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.leftMargin: 16
                    anchors.rightMargin: 16
                    anchors.topMargin: 1
                    height: 1
                    color: Qt.rgba(1, 0.98, 0.94, 0.28)
                }

                SequentialAnimation {
                    id: shakeAnim
                    NumberAnimation { target: passwordPill; property: "x"; to: -10; duration: 55; easing.type: Easing.InOutQuad }
                    NumberAnimation { target: passwordPill; property: "x"; to: 10;  duration: 60; easing.type: Easing.InOutQuad }
                    NumberAnimation { target: passwordPill; property: "x"; to: -6;  duration: 55; easing.type: Easing.InOutQuad }
                    NumberAnimation { target: passwordPill; property: "x"; to: 5;   duration: 50; easing.type: Easing.InOutQuad }
                    NumberAnimation { target: passwordPill; property: "x"; to: 0;   duration: 45; easing.type: Easing.OutQuad }
                }

                TextInput {
                    id: passwordInput
                    anchors.fill: parent
                    anchors.leftMargin: 18
                    anchors.rightMargin: 44
                    verticalAlignment: TextInput.AlignVCenter
                    echoMode: TextInput.Password
                    passwordCharacter: "●"
                    color: "#FFFFFF"
                    selectionColor: "#D4A373"
                    font.family: "Inter"
                    font.pixelSize: 13
                    focus: true
                    enabled: !root.authenticating
                    Keys.onReturnPressed: root.submitLogin()
                    Keys.onEnterPressed: root.submitLogin()
                    onTextChanged: root.errorText = ""

                    Text {
                        anchors.fill: parent
                        verticalAlignment: Text.AlignVCenter
                        text: "Enter Password"
                        color: Qt.rgba(0.95, 0.92, 0.88, 0.46)
                        font.family: "Inter"
                        font.pixelSize: 13
                        visible: passwordInput.text.length === 0
                    }
                }

                // Inline macOS circular submit arrow button
                Rectangle {
                    anchors.right: parent.right
                    anchors.rightMargin: 5
                    anchors.verticalCenter: parent.verticalCenter
                    width: 30
                    height: 30
                    radius: 15
                    color: submitMouse.containsMouse
                        ? Qt.rgba(0.96, 0.86, 0.74, 0.34)
                        : (passwordInput.text.length > 0 ? Qt.rgba(0.96, 0.86, 0.74, 0.22) : Qt.rgba(1, 1, 1, 0.10))
                    border.width: 1
                    border.color: Qt.rgba(1, 0.96, 0.92, 0.25)
                    Behavior on color { ColorAnimation { duration: 120 } }

                    Text {
                        anchors.centerIn: parent
                        text: root.authenticating ? "⋯" : "→"
                        color: "#FFFFFF"
                        font.pixelSize: 14
                        font.weight: Font.DemiBold
                    }

                    MouseArea {
                        id: submitMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.submitLogin()
                    }
                }
            }
        }

        // Subtitle / Caps Lock / Error feedback
        Text {
            Layout.alignment: Qt.AlignHCenter
            text: root.errorText.length > 0
                ? root.errorText
                : (root.capsOn ? "Caps Lock is On" : "Enter Password to Unlock")
            color: root.errorText.length > 0
                ? "#FF7B72"
                : (root.capsOn ? "#F0C987" : Qt.rgba(0.92, 0.89, 0.85, 0.62))
            font.family: "Inter"
            font.pixelSize: 12
            font.weight: Font.Medium
        }
    }

    // 5. Conjunction Quirk — Bottom-Left Live Readiness Pill
    Rectangle {
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        anchors.bottomMargin: 22
        anchors.leftMargin: 24
        height: 28
        width: quirkRow.implicitWidth + 24
        radius: 14
        color: Qt.rgba(0.08, 0.08, 0.09, 0.52)
        border.width: 1
        border.color: Qt.rgba(1, 0.96, 0.92, 0.14)

        RowLayout {
            id: quirkRow
            anchors.centerIn: parent
            spacing: 8

            Rectangle {
                width: 7; height: 7; radius: 3.5
                color: "#DFB88C"
                SequentialAnimation on opacity {
                    loops: Animation.Infinite
                    NumberAnimation { to: 0.42; duration: 1500; easing.type: Easing.InOutSine }
                    NumberAnimation { to: 1.00; duration: 1500; easing.type: Easing.InOutSine }
                }
            }

            Text {
                text: "Conjunction OS 45  •  Wayland  •  Windows Layer Ready"
                color: Qt.rgba(0.92, 0.89, 0.85, 0.78)
                font.family: "Inter"
                font.pixelSize: 11
                font.weight: Font.Medium
            }
        }
    }

    // 6. Bottom-Right macOS Circular Frosted Power Pill Row (Sleep / Restart / Shut Down)
    RowLayout {
        anchors.bottom: parent.bottom
        anchors.right: parent.right
        anchors.bottomMargin: 20
        anchors.rightMargin: 24
        spacing: 14

        Repeater {
            model: [
                { "label": "Sleep",     "glyph": "☾", "act": "sleep",   "avail": (typeof sddm === "undefined" || sddm.canSuspend) },
                { "label": "Restart",   "glyph": "↻", "act": "restart", "avail": (typeof sddm === "undefined" || sddm.canReboot) },
                { "label": "Shut Down", "glyph": "⏻", "act": "power",   "avail": (typeof sddm === "undefined" || sddm.canPowerOff) }
            ]
            delegate: ColumnLayout {
                required property var modelData
                visible: modelData.avail
                spacing: 5

                Rectangle {
                    Layout.alignment: Qt.AlignHCenter
                    width: 34; height: 34; radius: 17
                    color: pMa.containsMouse ? Qt.rgba(1, 0.96, 0.92, 0.24) : Qt.rgba(0.10, 0.10, 0.11, 0.56)
                    border.width: 1
                    border.color: pMa.containsMouse ? Qt.rgba(1, 0.96, 0.92, 0.36) : Qt.rgba(1, 0.96, 0.92, 0.16)
                    Behavior on color { ColorAnimation { duration: 120 } }

                    Text {
                        anchors.centerIn: parent
                        text: modelData.glyph
                        color: "#F5F2EE"
                        font.pixelSize: 15
                    }

                    MouseArea {
                        id: pMa
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (typeof sddm === "undefined") return;
                            if (modelData.act === "sleep") sddm.suspend();
                            else if (modelData.act === "restart") sddm.reboot();
                            else if (modelData.act === "power") sddm.powerOff();
                        }
                    }
                }

                Text {
                    Layout.alignment: Qt.AlignHCenter
                    text: modelData.label
                    color: Qt.rgba(0.94, 0.91, 0.87, 0.78)
                    font.family: "Inter"
                    font.pixelSize: 11
                    font.weight: Font.Medium
                }
            }
        }
    }

    function submitLogin() {
        if (root.authenticating || typeof sddm === "undefined") return;
        root.authenticating = true;
        root.errorText = "";
        sddm.login(root.currentUserName, passwordInput.text, root.sessionIndex);
    }

    Connections {
        target: typeof sddm !== "undefined" ? sddm : null
        function onLoginFailed() {
            root.authenticating = false;
            root.errorText = "Incorrect password — please try again.";
            passwordInput.selectAll();
            passwordInput.forceActiveFocus();
            shakeAnim.restart();
        }
        function onLoginSucceeded() {
            root.authenticating = false;
            root.errorText = "";
        }
    }

    Component.onCompleted: {
        passwordInput.forceActiveFocus();
    }
}
