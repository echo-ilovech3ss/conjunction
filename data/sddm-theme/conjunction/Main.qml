import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Effects

Item {
    id: root
    width: 1440
    height: 900

    // Responsive UI scale: fits cleanly from 1024x768 up to 4K displays.
    readonly property real uiScale: Math.max(0.85, Math.min(2.0, Math.min(width / 1440.0, height / 900.0)))
    function px(n) { return Math.round(n * uiScale); }

    property int userIndex: Math.max(0, userModel ? userModel.lastIndex : 0)
    property int sessionIndex: Math.max(0, sessionModel ? sessionModel.lastIndex : 0)
    property bool authenticating: false
    property string errorText: ""
    property bool showPassword: false
    property bool oskOpen: false
    readonly property bool vkbAvailable: vkbLoader.status === Loader.Ready
    property bool capsOn: typeof keyboard !== "undefined" && keyboard ? keyboard.capsLock : false

    readonly property bool hasMultipleUsers: userModel && userModel.count > 1
    // Space the open keyboard takes from the bottom edge; everything else moves up by this much.
    readonly property real oskHeight: oskOpen && vkbAvailable ? vkbLoader.height + root.px(12) : 0

    // The greeter runs before any user's settings exist, so these come from theme.conf.
    readonly property bool lightMode: configValue("appearance") === "light"
    readonly property bool reducedMotion: configValue("reducedMotion") === "true"
    function configValue(key) {
        return typeof config !== "undefined" && config && config[key] !== undefined
            ? String(config[key]).toLowerCase() : "";
    }
    function dur(ms) { return reducedMotion ? 0 : ms; }

    readonly property string currentUserName: {
        if (!userModel || userModel.count === 0) return "user";
        var idx = userModel.index(userIndex, 0);
        return userModel.data(idx, Qt.UserRole + 1) || userModel.data(idx, Qt.DisplayRole) || "user";
    }
    readonly property string currentDisplayName: {
        if (!userModel || userModel.count === 0) return qsTr("User");
        var idx = userModel.index(userIndex, 0);
        var realName = userModel.data(idx, Qt.UserRole + 2);
        return (realName && String(realName).length > 0) ? String(realName) : currentUserName;
    }
    readonly property string currentAvatarSource: {
        if (userModel && userModel.count > 0) {
            var idx = userModel.index(userIndex, 0);
            var iconPath = userModel.data(idx, Qt.UserRole + 4);
            if (iconPath && String(iconPath).length > 0 && String(iconPath).indexOf("face.icon") !== -1) {
                var s = String(iconPath);
                return s.startsWith("file://") ? s : ("file://" + s);
            }
            if (iconPath && String(iconPath).startsWith("/") && String(iconPath).indexOf("default") === -1) {
                return "file://" + String(iconPath);
            }
        }
        return "file:///home/" + currentUserName + "/.face.icon";
    }
    readonly property string currentSessionName: {
        if (!sessionModel || sessionModel.count === 0) return "Conjunction";
        var idx = sessionModel.index(sessionIndex, 0);
        return sessionModel.data(idx, Qt.DisplayRole) || "Conjunction";
    }

    // 1. Full-bleed wallpaper with subtle entrance settle + soft focus blur
    Rectangle {
        anchors.fill: parent
        color: "#091732"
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
        Accessible.ignored: true
        Component.onCompleted: { if (root.reducedMotion) scale = 1.0; else bgSettle.start(); }
        NumberAnimation on scale {
            id: bgSettle
            running: false
            from: 1.035
            to: 1.0
            duration: 900
            easing.type: Easing.OutCubic
        }
    }

    MultiEffect {
        anchors.fill: bgImage
        source: bgImage
        blurEnabled: true
        blur: passwordInput.text.length > 0 || root.oskOpen ? 0.32 : 0.08
        blurMax: 32
        Behavior on blur { NumberAnimation { duration: root.dur(280); easing.type: Easing.OutCubic } }
    }

    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            GradientStop { position: 0.00; color: Qt.rgba(0.02, 0.02, 0.03, 0.36) }
            GradientStop { position: 0.35; color: Qt.rgba(0.02, 0.02, 0.03, 0.08) }
            GradientStop { position: 0.72; color: Qt.rgba(0.02, 0.02, 0.03, 0.28) }
            GradientStop { position: 1.00; color: Qt.rgba(0.02, 0.02, 0.03, 0.62) }
        }
    }

    // 2. Clean minimalist top status bar
    RowLayout {
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.topMargin: root.px(14)
        anchors.leftMargin: root.px(24)
        anchors.rightMargin: root.px(24)
        spacing: root.px(16)

        RowLayout {
            spacing: root.px(8)
            Image {
                source: "file:///usr/share/conjunction/assets/conjunction-topbar-mark.png"
                Layout.preferredWidth: root.px(18)
                Layout.preferredHeight: root.px(18)
                fillMode: Image.PreserveAspectFit
                smooth: true
                visible: status === Image.Ready
                Accessible.ignored: true
            }
            Text {
                text: "Conjunction"
                color: Qt.rgba(0.96, 0.94, 0.92, 0.90)
                font.family: "Inter"
                font.pixelSize: root.px(13)
                font.weight: Font.DemiBold
            }
        }

        Item { Layout.fillWidth: true }

        // Session switcher (shown cleanly when multiple sessions exist)
        Rectangle {
            visible: sessionModel && sessionModel.count > 1
            implicitWidth: sessionLabel.implicitWidth + root.px(16)
            implicitHeight: root.px(28)
            radius: root.px(14)
            color: sessionMouse.containsMouse || activeFocus ? Qt.rgba(1, 1, 1, 0.16) : "transparent"
            border.width: activeFocus ? 2 : 0
            border.color: "#7DD3FC"
            activeFocusOnTab: true
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("Session: %1. Click to switch.").arg(root.currentSessionName)
            Accessible.onPressAction: root.cycleSession()
            Keys.onReturnPressed: root.cycleSession()
            Keys.onEnterPressed: root.cycleSession()
            Keys.onSpacePressed: root.cycleSession()

            Text {
                id: sessionLabel
                anchors.centerIn: parent
                text: root.currentSessionName + " ▾"
                color: sessionMouse.containsMouse
                    ? Qt.rgba(1.0, 0.98, 0.95, 1.0)
                    : Qt.rgba(0.95, 0.93, 0.90, 0.82)
                font.family: "Inter"
                font.pixelSize: root.px(13)
                font.weight: Font.Medium
            }

            MouseArea {
                id: sessionMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: root.cycleSession()
            }
        }

        Text {
            text: (typeof sddm !== "undefined" && sddm.hostName) ? sddm.hostName : ""
            visible: text.length > 0
            color: Qt.rgba(0.95, 0.93, 0.90, 0.56)
            font.family: "Inter"
            font.pixelSize: root.px(13)
            font.weight: Font.Medium
        }
    }

    // 3. Upper-Third Date & Clock (nudged gently up when on-screen keyboard is open)
    ColumnLayout {
        anchors.top: parent.top
        anchors.topMargin: root.oskOpen ? root.px(52) : Math.round(parent.height * 0.115)
        anchors.horizontalCenter: parent.horizontalCenter
        spacing: root.px(2)
        Behavior on anchors.topMargin { NumberAnimation { duration: root.dur(220); easing.type: Easing.OutCubic } }

        Text {
            id: dateLabel
            Layout.alignment: Qt.AlignHCenter
            text: Qt.formatDate(new Date(), "dddd, MMMM d")
            color: Qt.rgba(0.96, 0.94, 0.91, 0.88)
            font.family: "Inter"
            font.pixelSize: root.oskOpen ? root.px(18) : root.px(22)
            font.weight: Font.DemiBold
        }

        Text {
            id: clockLabel
            Layout.alignment: Qt.AlignHCenter
            text: Qt.formatTime(new Date(), "h:mm")
            color: Qt.rgba(0.99, 0.97, 0.95, 0.94)
            font.family: "Inter"
            font.pixelSize: root.oskOpen ? root.px(64) : root.px(102)
            font.weight: Font.DemiBold
            font.letterSpacing: root.oskOpen ? -2.0 : -3.2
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

    // 4. Lower-Third User Avatar & Frosted Glass Password Entry
    ColumnLayout {
        id: loginCluster
        anchors.bottom: parent.bottom
        anchors.bottomMargin: root.oskOpen
            ? root.oskHeight + root.px(24)
            : Math.round(parent.height * 0.145)
        anchors.horizontalCenter: parent.horizontalCenter
        spacing: root.px(14)
        Behavior on anchors.bottomMargin { NumberAnimation { duration: root.dur(220); easing.type: Easing.OutCubic } }

        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            spacing: root.px(18)

            // Previous user button
            Rectangle {
                visible: root.hasMultipleUsers
                Layout.preferredWidth: root.px(32)
                Layout.preferredHeight: root.px(32)
                radius: root.px(16)
                color: prevMa.containsMouse || activeFocus ? Qt.rgba(1, 1, 1, 0.24) : Qt.rgba(1, 1, 1, 0.12)
                border.width: activeFocus ? 2 : 1
                border.color: activeFocus ? "#7DD3FC" : Qt.rgba(1, 1, 1, 0.18)
                activeFocusOnTab: true
                Accessible.role: Accessible.Button
                Accessible.name: qsTr("Previous person")
                Accessible.onPressAction: root.stepUser(-1)
                Keys.onReturnPressed: root.stepUser(-1)
                Keys.onEnterPressed: root.stepUser(-1)
                Keys.onSpacePressed: root.stepUser(-1)
                Text { anchors.centerIn: parent; text: "‹"; color: "#F0F7FF"; font.pixelSize: root.px(18) }
                MouseArea {
                    id: prevMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    onClicked: root.stepUser(-1)
                }
            }

            // Circular avatar ring
            Rectangle {
                Layout.preferredWidth: root.oskOpen ? root.px(72) : root.px(92)
                Layout.preferredHeight: root.oskOpen ? root.px(72) : root.px(92)
                radius: width / 2
                gradient: Gradient {
                    GradientStop { position: 0.0; color: "#7DD3FC" }
                    GradientStop { position: 0.5; color: "#3B82F6" }
                    GradientStop { position: 1.0; color: "#6D28D9" }
                }
                Accessible.role: Accessible.Graphic
                Accessible.name: root.currentDisplayName

                Rectangle {
                    id: avatarInner
                    anchors.fill: parent
                    anchors.margins: Math.max(2, root.px(2.5))
                    radius: width / 2
                    clip: true
                    gradient: Gradient {
                        GradientStop { position: 0.0; color: "#132B57" }
                        GradientStop { position: 1.0; color: "#090F1E" }
                    }

                    Text {
                        visible: avatarImg.status !== Image.Ready
                        anchors.centerIn: parent
                        text: root.currentDisplayName.charAt(0).toUpperCase()
                        color: "#E0F2FE"
                        font.family: "Inter"
                        font.pixelSize: root.oskOpen ? root.px(28) : root.px(36)
                        font.weight: Font.DemiBold
                    }

                    Image {
                        id: avatarImg
                        anchors.fill: parent
                        source: root.currentAvatarSource
                        fillMode: Image.PreserveAspectCrop
                        smooth: true
                        mipmap: true
                        visible: false
                    }

                    Rectangle {
                        id: avatarCircleMask
                        anchors.fill: parent
                        radius: width / 2
                        visible: false
                        layer.enabled: true
                    }

                    MultiEffect {
                        anchors.fill: parent
                        source: avatarImg
                        maskEnabled: true
                        maskSource: avatarCircleMask
                        visible: avatarImg.status === Image.Ready
                    }
                }
            }

            // Next user button
            Rectangle {
                visible: root.hasMultipleUsers
                Layout.preferredWidth: root.px(32)
                Layout.preferredHeight: root.px(32)
                radius: root.px(16)
                color: nextMa.containsMouse || activeFocus ? Qt.rgba(1, 1, 1, 0.24) : Qt.rgba(1, 1, 1, 0.12)
                border.width: activeFocus ? 2 : 1
                border.color: activeFocus ? "#7DD3FC" : Qt.rgba(1, 1, 1, 0.18)
                activeFocusOnTab: true
                Accessible.role: Accessible.Button
                Accessible.name: qsTr("Next person")
                Accessible.onPressAction: root.stepUser(1)
                Keys.onReturnPressed: root.stepUser(1)
                Keys.onEnterPressed: root.stepUser(1)
                Keys.onSpacePressed: root.stepUser(1)
                Text { anchors.centerIn: parent; text: "›"; color: "#F0F7FF"; font.pixelSize: root.px(18) }
                MouseArea {
                    id: nextMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    onClicked: root.stepUser(1)
                }
            }
        }

        // User Display Name
        Text {
            Layout.alignment: Qt.AlignHCenter
            text: root.currentDisplayName
            color: "#F0F7FF"
            font.family: "Inter"
            font.pixelSize: root.px(21)
            font.weight: Font.DemiBold
        }

        // Frosted Glass Password Field with Show/Hide toggle and shake feedback
        Item {
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: root.px(300)
            Layout.preferredHeight: root.px(44)

            Rectangle {
                id: passwordPill
                width: parent.width
                height: parent.height
                radius: height / 2
                color: Qt.rgba(0.14, 0.13, 0.13, 0.68)
                border.width: passwordInput.activeFocus ? 2 : 1
                border.color: root.errorText.length > 0
                    ? "#FF7B72"
                    : (passwordInput.activeFocus
                        ? Qt.rgba(0.96, 0.88, 0.78, 0.62)
                        : Qt.rgba(1.0, 0.98, 0.95, 0.24))

                Rectangle {
                    anchors.top: parent.top
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.leftMargin: root.px(18)
                    anchors.rightMargin: root.px(18)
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
                    anchors.leftMargin: root.px(18)
                    anchors.rightMargin: root.px(88)
                    verticalAlignment: TextInput.AlignVCenter
                    echoMode: root.showPassword ? TextInput.Normal : TextInput.Password
                    passwordCharacter: "●"
                    inputMethodHints: Qt.ImhSensitiveData | Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase
                    color: "#FFFFFF"
                    selectionColor: "#D4A373"
                    font.family: "Inter"
                    font.pixelSize: root.px(14)
                    focus: true
                    enabled: !root.authenticating
                    Accessible.role: Accessible.EditableText
                    Accessible.name: qsTr("Password for %1").arg(root.currentDisplayName)
                    Accessible.passwordEdit: !root.showPassword
                    Keys.onReturnPressed: root.submitLogin()
                    Keys.onEnterPressed: root.submitLogin()
                    Keys.onPressed: function(event) {
                        if (event.key === Qt.Key_CapsLock && typeof keyboard !== "undefined" && keyboard) {
                            root.capsOn = keyboard.capsLock;
                        }
                    }
                    onTextChanged: root.errorText = ""

                    Text {
                        anchors.fill: parent
                        verticalAlignment: TextInput.AlignVCenter
                        text: qsTr("Enter Password")
                        color: Qt.rgba(0.95, 0.92, 0.88, 0.52)
                        font.family: "Inter"
                        font.pixelSize: root.px(14)
                        visible: passwordInput.text.length === 0
                    }
                }

                // Show / Hide password button
                Rectangle {
                    id: eyeBtn
                    anchors.right: submitBtn.left
                    anchors.rightMargin: root.px(6)
                    anchors.verticalCenter: parent.verticalCenter
                    width: root.px(32)
                    height: root.px(32)
                    radius: width / 2
                    color: eyeMouse.containsMouse || root.showPassword
                        ? Qt.rgba(1, 1, 1, 0.20)
                        : "transparent"
                    border.width: eyeBtn.activeFocus ? 2 : 0
                    border.color: "#7DD3FC"
                    activeFocusOnTab: true
                    Accessible.role: Accessible.CheckBox
                    Accessible.name: root.showPassword ? qsTr("Hide password") : qsTr("Show password")
                    Accessible.checkable: true
                    Accessible.checked: root.showPassword
                    Accessible.onPressAction: root.showPassword = !root.showPassword
                    Keys.onReturnPressed: root.showPassword = !root.showPassword
                    Keys.onEnterPressed: root.showPassword = !root.showPassword
                    Keys.onSpacePressed: root.showPassword = !root.showPassword

                    Text {
                        anchors.centerIn: parent
                        text: root.showPassword ? qsTr("Hide") : qsTr("Show")
                        color: Qt.rgba(0.96, 0.94, 0.91, 0.90)
                        font.family: "Inter"
                        font.pixelSize: root.px(10)
                        font.weight: Font.DemiBold
                    }

                    MouseArea {
                        id: eyeMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            root.showPassword = !root.showPassword;
                            passwordInput.forceActiveFocus();
                        }
                    }
                }

                // Submit arrow button
                Rectangle {
                    id: submitBtn
                    anchors.right: parent.right
                    anchors.rightMargin: root.px(6)
                    anchors.verticalCenter: parent.verticalCenter
                    width: root.px(32)
                    height: root.px(32)
                    radius: width / 2
                    color: submitMouse.containsMouse
                        ? Qt.rgba(0.96, 0.86, 0.74, 0.36)
                        : (passwordInput.text.length > 0 ? Qt.rgba(0.96, 0.86, 0.74, 0.24) : Qt.rgba(1, 1, 1, 0.12))
                    border.width: submitBtn.activeFocus ? 2 : 1
                    border.color: submitBtn.activeFocus ? "#7DD3FC" : Qt.rgba(1, 0.96, 0.92, 0.28)
                    activeFocusOnTab: true
                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("Sign in")
                    Accessible.onPressAction: root.submitLogin()
                    Keys.onReturnPressed: root.submitLogin()
                    Keys.onEnterPressed: root.submitLogin()
                    Keys.onSpacePressed: root.submitLogin()
                    Behavior on color { ColorAnimation { duration: root.dur(120) } }

                    Text {
                        anchors.centerIn: parent
                        text: root.authenticating ? "⋯" : "→"
                        color: "#FFFFFF"
                        font.pixelSize: root.px(15)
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

        // Friendly error message, Caps Lock warning, or gentle hint
        ColumnLayout {
            Layout.alignment: Qt.AlignHCenter
            spacing: root.px(4)

            Text {
                Layout.alignment: Qt.AlignHCenter
                visible: root.errorText.length > 0
                text: root.errorText
                color: "#FF8A80"
                font.family: "Inter"
                font.pixelSize: root.px(13)
                font.weight: Font.DemiBold
                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
            }

            Rectangle {
                Layout.alignment: Qt.AlignHCenter
                visible: root.capsOn
                implicitWidth: capsRow.implicitWidth + root.px(20)
                implicitHeight: root.px(26)
                radius: root.px(13)
                color: Qt.rgba(0.94, 0.72, 0.28, 0.22)
                border.width: 1
                border.color: Qt.rgba(0.98, 0.82, 0.45, 0.65)
                Accessible.role: Accessible.AlertMessage
                Accessible.name: qsTr("Caps Lock is on. Letters will be typed in capitals.")

                Row {
                    id: capsRow
                    anchors.centerIn: parent
                    spacing: root.px(6)
                    Text { text: "⇪"; color: "#FBD38D"; font.pixelSize: root.px(13); anchors.verticalCenter: parent.verticalCenter }
                    Text {
                        text: qsTr("Caps Lock is on")
                        color: "#FBD38D"
                        font.family: "Inter"
                        font.pixelSize: root.px(12)
                        font.weight: Font.DemiBold
                        anchors.verticalCenter: parent.verticalCenter
                    }
                }
            }

            Text {
                Layout.alignment: Qt.AlignHCenter
                visible: root.errorText.length === 0 && !root.capsOn
                text: root.authenticating ? qsTr("Signing you in…") : qsTr("Type your password and press Enter")
                color: Qt.rgba(0.94, 0.91, 0.88, 0.72)
                font.family: "Inter"
                font.pixelSize: root.px(13)
                font.weight: Font.Medium
            }
        }
    }

    // 5. Bottom-Left On-Screen Keyboard toggle (hidden when Qt Virtual Keyboard is not installed)
    RowLayout {
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        anchors.bottomMargin: root.oskOpen ? root.oskHeight + root.px(10) : root.px(22)
        Behavior on anchors.bottomMargin { NumberAnimation { duration: root.dur(220); easing.type: Easing.OutCubic } }
        anchors.leftMargin: root.px(26)
        visible: root.vkbAvailable
        spacing: root.px(8)
        z: 20

        ColumnLayout {
            spacing: root.px(5)

            Rectangle {
                id: oskBtn
                Layout.alignment: Qt.AlignHCenter
                Layout.preferredWidth: root.px(38)
                Layout.preferredHeight: root.px(38)
                radius: width / 2
                color: root.oskOpen
                    ? Qt.rgba(0.49, 0.83, 0.99, 0.34)
                    : (oskMa.containsMouse || oskBtn.activeFocus ? Qt.rgba(1, 0.96, 0.92, 0.24) : Qt.rgba(0.10, 0.10, 0.11, 0.62))
                border.width: oskBtn.activeFocus ? 2 : 1
                border.color: oskBtn.activeFocus
                    ? "#7DD3FC"
                    : (root.oskOpen ? Qt.rgba(0.49, 0.83, 0.99, 0.72) : Qt.rgba(1, 0.96, 0.92, 0.22))
                activeFocusOnTab: true
                Accessible.role: Accessible.CheckBox
                Accessible.name: root.oskOpen ? qsTr("Hide on-screen keyboard") : qsTr("Show on-screen keyboard")
                Accessible.checkable: true
                Accessible.checked: root.oskOpen
                Accessible.onPressAction: root.toggleKeyboard()
                Keys.onReturnPressed: root.toggleKeyboard()
                Keys.onEnterPressed: root.toggleKeyboard()
                Keys.onSpacePressed: root.toggleKeyboard()
                Behavior on color { ColorAnimation { duration: root.dur(120) } }

                Text {
                    anchors.centerIn: parent
                    text: "⌨"
                    color: "#F0F7FF"
                    font.pixelSize: root.px(17)
                }

                MouseArea {
                    id: oskMa
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: root.toggleKeyboard()
                }
            }

            Text {
                Layout.alignment: Qt.AlignHCenter
                text: root.oskOpen ? qsTr("Hide Keys") : qsTr("Keyboard")
                color: Qt.rgba(0.94, 0.91, 0.87, 0.84)
                font.family: "Inter"
                font.pixelSize: root.px(11)
                font.weight: Font.Medium
            }
        }
    }

    // 6. Bottom-Right Power Controls (Sleep / Restart / Shut Down)
    RowLayout {
        anchors.bottom: parent.bottom
        anchors.right: parent.right
        anchors.bottomMargin: root.oskOpen ? root.oskHeight + root.px(10) : root.px(22)
        Behavior on anchors.bottomMargin { NumberAnimation { duration: root.dur(220); easing.type: Easing.OutCubic } }
        anchors.rightMargin: root.px(26)
        spacing: root.px(18)
        z: 20

        Repeater {
            model: [
                { "label": qsTr("Sleep"),     "glyph": "☾", "act": "sleep",   "avail": (typeof sddm === "undefined" || sddm.canSuspend) },
                { "label": qsTr("Restart"),   "glyph": "↻", "act": "restart", "avail": (typeof sddm === "undefined" || sddm.canReboot) },
                { "label": qsTr("Shut Down"), "glyph": "⏻", "act": "power",   "avail": (typeof sddm === "undefined" || sddm.canPowerOff) }
            ]
            delegate: ColumnLayout {
                id: pCol
                required property var modelData
                visible: modelData.avail
                spacing: root.px(5)

                Rectangle {
                    id: pCircle
                    Layout.alignment: Qt.AlignHCenter
                    Layout.preferredWidth: root.px(38)
                    Layout.preferredHeight: root.px(38)
                    radius: width / 2
                    color: pMa.containsMouse || pCircle.activeFocus ? Qt.rgba(1, 0.96, 0.92, 0.26) : Qt.rgba(0.10, 0.10, 0.11, 0.62)
                    border.width: pCircle.activeFocus ? 2 : 1
                    border.color: pCircle.activeFocus ? "#7DD3FC" : (pMa.containsMouse ? Qt.rgba(1, 0.96, 0.92, 0.40) : Qt.rgba(1, 0.96, 0.92, 0.22))
                    activeFocusOnTab: true
                    Accessible.role: Accessible.Button
                    Accessible.name: pCol.modelData.label
                    Accessible.onPressAction: root.powerAction(pCol.modelData.act)
                    Keys.onReturnPressed: root.powerAction(pCol.modelData.act)
                    Keys.onEnterPressed: root.powerAction(pCol.modelData.act)
                    Keys.onSpacePressed: root.powerAction(pCol.modelData.act)
                    Behavior on color { ColorAnimation { duration: root.dur(120) } }

                    Text {
                        anchors.centerIn: parent
                        text: pCol.modelData.glyph
                        color: "#F0F7FF"
                        font.pixelSize: root.px(16)
                    }

                    MouseArea {
                        id: pMa
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.powerAction(pCol.modelData.act)
                    }
                }

                Text {
                    Layout.alignment: Qt.AlignHCenter
                    text: pCol.modelData.label
                    color: Qt.rgba(0.94, 0.91, 0.87, 0.84)
                    font.family: "Inter"
                    font.pixelSize: root.px(11)
                    font.weight: Font.Medium
                }
            }
        }
    }

    // 7. On-screen keyboard. Its import of QtQuick.VirtualKeyboard lives in a separate file behind this
    // Loader, so a missing qt6-qtvirtualkeyboard only hides the toggle; password sign-in keeps working.
    Loader {
        id: vkbLoader
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: root.oskOpen ? root.px(12) : -(height + root.px(24))
        z: 30
        asynchronous: true
        visible: root.oskOpen || vkbSlide.running
        source: "OnScreenKeyboard.qml"
        Behavior on anchors.bottomMargin {
            enabled: vkbLoader.status === Loader.Ready
            NumberAnimation { id: vkbSlide; duration: root.dur(220); easing.type: Easing.OutCubic }
        }
    }

    Binding {
        target: vkbLoader.item
        when: vkbLoader.status === Loader.Ready
        property: "maxWidth"
        value: root.width - root.px(24)
    }
    Binding {
        target: vkbLoader.item
        when: vkbLoader.status === Loader.Ready
        property: "maxHeight"
        value: Math.min(Math.round(root.height * 0.38), root.px(360))
    }
    Binding {
        target: vkbLoader.item
        when: vkbLoader.status === Loader.Ready
        property: "lightMode"
        value: root.lightMode
    }

    Connections {
        target: vkbLoader.item
        ignoreUnknownSignals: true
        // The keyboard's own "hide" key. It also goes inactive while the password field is disabled
        // during sign-in; stay open then, in case the password was wrong.
        function onDismissed() {
            if (!root.authenticating && passwordInput.activeFocus) root.oskOpen = false;
        }
    }

    function stepUser(delta) {
        if (!userModel || userModel.count < 2) return;
        root.userIndex = (root.userIndex + delta + userModel.count) % userModel.count;
        root.errorText = "";
        passwordInput.text = "";
        passwordInput.forceActiveFocus();
    }

    function cycleSession() {
        if (sessionModel && sessionModel.count > 1) {
            root.sessionIndex = (root.sessionIndex + 1) % sessionModel.count;
        }
    }

    function toggleKeyboard() {
        if (!root.vkbAvailable) return;
        root.oskOpen = !root.oskOpen;
        passwordInput.forceActiveFocus();
        if (root.oskOpen) Qt.inputMethod.show();
        else Qt.inputMethod.hide();
    }

    function powerAction(act) {
        if (typeof sddm === "undefined") return;
        if (act === "sleep") sddm.suspend();
        else if (act === "restart") sddm.reboot();
        else if (act === "power") sddm.powerOff();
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
            root.errorText = qsTr("That password didn't work. Please try again.");
            passwordInput.selectAll();
            passwordInput.forceActiveFocus();
            if (!root.reducedMotion) shakeAnim.restart();
        }
        function onLoginSucceeded() {
            // Stay locked: the desktop is already starting, and a second Enter must not sign in again.
            root.errorText = "";
        }
    }

    Connections {
        target: typeof keyboard !== "undefined" ? keyboard : null
        function onCapsLockChanged() {
            root.capsOn = keyboard.capsLock;
        }
    }

    Component.onCompleted: {
        passwordInput.forceActiveFocus();
    }
}
