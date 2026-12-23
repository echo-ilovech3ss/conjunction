import QtQuick
import QtQuick.Layouts
import Conjunction.Design
import Conjunction.Controls as Controls
import "../components"

Page {
    id: page
    maxWidth: 520

    // "" = list, otherwise the network being joined
    property string joining: ""
    property bool joiningLocked: true
    property bool other: false
    property bool showList: false
    readonly property bool form: joining !== "" || other
    readonly property bool listVisible: !form && Net.hasWifi && Net.wifiEnabled && !Net.wifiBlocked && (!Net.online || showList)

    title: form ? (other ? qsTr("Join another network") : qsTr("Join “%1”").arg(joining))
         : Net.online ? qsTr("You're connected")
         : qsTr("Connect to the internet")
    subtitle: form ? (joiningLocked && !other ? qsTr("Type your Wi-Fi password. It's often printed on a sticker on your Wi-Fi box.") : "")
            : Net.online ? (Net.wired ? qsTr("This computer is online through a network cable.")
                            : Net.connectedName !== "" ? qsTr("This computer is online using “%1”.").arg(Net.connectedName)
                            : qsTr("This computer is online."))
            : Net.needsSignIn ? qsTr("Almost there. This network wants you to sign in on its own web page first.")
            : !Net.ready ? qsTr("Looking for the internet…")
            : !Net.available ? qsTr("We can't check your connection right now. You can skip this and carry on.")
            : !Net.hasWifi ? qsTr("We couldn't find Wi-Fi on this computer. Plug in a network cable, or skip this and carry on.")
            : Net.wifiBlocked ? qsTr("Wi-Fi is switched off by a switch or key on your computer. Look for a key with a plane or antenna on it.")
            : !Net.wifiEnabled ? qsTr("Wi-Fi is turned off.")
            : qsTr("Choose your Wi-Fi network from the list.")

    function goBack() {
        if (!form) return false;
        leaveForm();
        return true;
    }
    function leaveForm() {
        if (Net.connecting) Net.cancelJoin();
        password.text = "";
        joining = "";
        other = false;
        Net.clearError();
    }
    function pick(network) {
        Net.clearError();
        joining = network.name;
        joiningLocked = network.locked;
        if (network.saved || !network.locked || network.work) Net.join(network.name, "");
        else Qt.callLater(password.forceActiveFocus);
    }
    function submit() {
        Net.join(other ? otherName.text.trim() : joining, password.text, other);
    }

    Component.onCompleted: Net.setActive(true)
    Component.onDestruction: { Net.setActive(false); if (Net.connecting) Net.cancelJoin(); }

    Connections {
        target: Net
        function onJoined() {
            password.text = "";
            page.joining = "";
            page.other = false;
            page.showList = false;
        }
    }

    Item {
        visible: Net.online && !page.form
        Layout.fillWidth: true
        implicitHeight: 72
        Rectangle {
            anchors.centerIn: parent
            width: 72; height: 72; radius: 36
            color: "#1F9D45"
            Icon { anchors.centerIn: parent; name: "check"; size: 44; color: "#FFFFFF" }
        }
    }

    Item {
        visible: !Net.ready
        Layout.fillWidth: true
        Layout.topMargin: 8
        implicitHeight: 36
        Controls.ActivityIndicator {
            anchors.centerIn: parent
            size: 32
        }
    }

    SetupButton {
        visible: Net.needsSignIn && !page.form
        Layout.alignment: Qt.AlignHCenter
        isDefault: true
        text: qsTr("Open the sign-in page")
        onClicked: Net.openSignInPage()
    }
    SetupButton {
        visible: Net.available && Net.hasWifi && !Net.wifiEnabled && !Net.wifiBlocked && !page.form
        Layout.alignment: Qt.AlignHCenter
        isDefault: !Net.online
        text: qsTr("Turn on Wi-Fi")
        onClicked: Net.turnOnWifi()
    }
    SetupButton {
        visible: Net.online && Net.hasWifi && Net.wifiEnabled && !page.showList && !page.form
        Layout.alignment: Qt.AlignHCenter
        text: Net.wired ? qsTr("Connect to Wi-Fi as well") : qsTr("Choose a different network")
        onClicked: page.showList = true
    }

    // ---- the list ----
    Label {
        visible: page.listVisible && Net.ready && Net.networks.length === 0
        horizontalAlignment: Text.AlignHCenter
        text: Net.scanning ? qsTr("Looking for networks…") : qsTr("No networks found yet. Make sure your Wi-Fi box is on.")
    }
    ColumnLayout {
        visible: page.listVisible
        Layout.fillWidth: true
        spacing: 8
        Accessible.role: Accessible.List
        Accessible.name: qsTr("Wi-Fi networks")
        Repeater {
            model: Net.networks
            delegate: ChoiceCard {
                id: networkRow
                required property var modelData
                Layout.fillWidth: true
                implicitHeight: 56
                selected: modelData.connected
                text: modelData.name
                description: (modelData.connected ? qsTr("Connected") + ", " : "") + modelData.signal
                             + (modelData.locked ? ", " + qsTr("needs a password") : ", " + qsTr("no password needed"))
                Accessible.role: Accessible.Button
                onClicked: if (!modelData.connected) page.pick(modelData)
                contentItem: RowLayout {
                    spacing: 14
                    Item { Layout.preferredWidth: 2 }
                    Icon {
                        name: "wifi"; size: 22
                        color: networkRow.modelData.connected ? Theme.accent : Theme.labelColor
                        opacity: networkRow.modelData.strength >= 60 ? 1 : networkRow.modelData.strength >= 30 ? 0.7 : 0.45
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 1
                        Text {
                            Layout.fillWidth: true
                            text: networkRow.modelData.name
                            textFormat: Text.PlainText
                            font: Typography.title3SemiBold
                            color: Theme.labelColor
                            elide: Text.ElideRight
                        }
                        Text {
                            Layout.fillWidth: true
                            text: networkRow.modelData.connected ? qsTr("Connected") : networkRow.modelData.signal
                            font: Typography.body
                            color: Theme.secondaryLabelColor
                        }
                    }
                    Icon { visible: networkRow.modelData.locked; name: "lock"; size: 18; color: Theme.secondaryLabelColor }
                    Item { Layout.preferredWidth: 6 }
                }
            }
        }
        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            Layout.topMargin: 6
            spacing: 12
            SetupButton {
                text: Net.scanning ? qsTr("Looking…") : qsTr("Look again")
                enabled: !Net.scanning
                onClicked: Net.rescan()
            }
            SetupButton {
                text: qsTr("My network isn't here")
                onClicked: { Net.clearError(); page.joiningLocked = true; page.other = true; Qt.callLater(otherName.forceActiveFocus); }
            }
        }
    }

    // ---- joining one network ----
    Card {
        visible: page.form
        Label { visible: page.other; text: qsTr("Network name"); font: Typography.title3SemiBold }
        SetupTextField {
            id: otherName
            visible: page.other
            Layout.fillWidth: true
            enabled: !Net.connecting
            Accessible.name: qsTr("Network name")
            onAccepted: password.forceActiveFocus()
        }
        Label {
            visible: password.visible
            text: page.other ? qsTr("Password (leave empty if there isn't one)") : qsTr("Password")
            font: Typography.title3SemiBold
        }
        SetupTextField {
            id: password
            visible: page.other || page.joiningLocked
            Layout.fillWidth: true
            echoMode: showPassword.checked ? TextInput.Normal : TextInput.Password
            inputMethodHints: Qt.ImhSensitiveData | Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase
            isError: Net.wrongPassword
            enabled: !Net.connecting
            Accessible.name: qsTr("Wi-Fi password")
            Accessible.passwordEdit: !showPassword.checked
            onTextEdited: Net.clearError()
            onAccepted: page.submit()
        }
        Controls.CheckBox {
            id: showPassword
            visible: password.visible
            text: qsTr("Show password")
            contentItem: Text {
                text: showPassword.text
                font: Typography.title3
                color: Theme.labelColor
                leftPadding: 28
                verticalAlignment: Text.AlignVCenter
            }
            KeyRing { control: showPassword; radius: 8 }
        }
        Label {
            visible: Net.error !== ""
            text: Net.error
            color: Theme.isDark ? "#FF8A84" : "#C4001A"
            Accessible.role: Accessible.AlertMessage
        }
        RowLayout {
            visible: Net.connecting
            spacing: 10
            Controls.ActivityIndicator { size: 20 }
            Label { text: qsTr("Connecting. This can take a moment…") }
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 4
            spacing: 12
            Item { Layout.fillWidth: true }
            SetupButton {
                text: Net.connecting ? qsTr("Cancel") : qsTr("Pick another network")
                onClicked: page.leaveForm()
            }
            SetupButton {
                text: qsTr("Connect")
                isDefault: true
                enabled: !Net.connecting && (!page.other || otherName.text.trim() !== "")
                onClicked: page.submit()
            }
        }
    }
    Label {
        visible: Net.error !== "" && !page.form
        horizontalAlignment: Text.AlignHCenter
        text: Net.error
        color: Theme.isDark ? "#FF8A84" : "#C4001A"
        Accessible.role: Accessible.AlertMessage
    }
}
