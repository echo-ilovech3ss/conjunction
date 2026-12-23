import QtQuick
import QtQuick.Layouts
import Conjunction.Design
import Conjunction.Controls as Controls
import "../components"

Page {
    maxWidth: 540
    title: Driver.state === "done" ? qsTr("Your graphics are ready") : qsTr("Get the best from your screen")
    subtitle: Driver.state === "done"
        ? (Driver.rebootRequired ? qsTr("They'll start working after you restart. You can do that at the end.") : "")
        : qsTr("This computer has an NVIDIA graphics card. Adding NVIDIA's own software makes games and videos run better.")

    Rectangle {
        visible: Driver.state === "done"
        Layout.alignment: Qt.AlignHCenter
        implicitWidth: 72; implicitHeight: 72; radius: 36
        color: "#1F9D45"
        Icon { anchors.centerIn: parent; name: "check"; size: 44; color: "#FFFFFF" }
    }

    Card {
        visible: Driver.state !== "done"
        Label { visible: Driver.cardName !== ""; text: Driver.cardName; textFormat: Text.PlainText; font: Typography.title3SemiBold }

        Label {
            visible: Driver.state === "idle" && Net.online
            text: qsTr("It's free and takes a few minutes. You may be asked for your computer password. When it's done, the computer needs a restart.")
        }
        Label {
            visible: Driver.state !== "installing" && !Net.online
            text: qsTr("You need to be connected to the internet for this. You can also skip it.")
        }
        Label {
            visible: Driver.secureBoot && Driver.state !== "installing" && Net.online
            text: qsTr("After restarting, your computer may show a blue screen asking you to approve the new software.")
            color: Theme.secondaryLabelColor
        }
        Label {
            visible: Driver.state === "failed" && Net.online
            text: Driver.error + " " + qsTr("Your screen will keep working the way it does now.")
            color: Theme.isDark ? "#FF8A84" : "#C4001A"
            Accessible.role: Accessible.AlertMessage
        }
        ColumnLayout {
            visible: Driver.state === "installing"
            Layout.fillWidth: true
            spacing: 12
            Label { text: qsTr("Installing… You can press Continue while this finishes.") }
            Controls.ProgressBar {
                Layout.fillWidth: true
                implicitHeight: 8
                from: 0; to: 100
                indeterminate: Driver.progress < 0
                value: Math.max(0, Driver.progress)
                Accessible.name: qsTr("Installing graphics software")
            }
        }
        RowLayout {
            visible: Driver.state !== "installing"
            Layout.fillWidth: true
            Item { Layout.fillWidth: true }
            SetupButton {
                visible: !Net.online
                text: qsTr("Connect to the internet")
                onClicked: Setup.stepIndex = Setup.steps.indexOf("wifi")
            }
            SetupButton {
                visible: Net.online
                text: Driver.state === "failed" ? qsTr("Try again") : qsTr("Install")
                isDefault: true
                onClicked: Driver.install()
            }
        }
    }
}
