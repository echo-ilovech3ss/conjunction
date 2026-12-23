import QtQuick
import QtQuick.Layouts
import Conjunction.Design
import "../components"

Page {
    title: qsTr("Welcome to your computer")
    subtitle: qsTr("Let's get a few things ready. It takes about two minutes, and you can skip anything or change it later.")

    Item {
        Layout.fillWidth: true
        Layout.topMargin: 12
        implicitHeight: 128

        Image {
            anchors.centerIn: parent
            width: 128
            height: 128
            source: "file:///usr/share/conjunction/assets/conjunction.png"
            sourceSize: Qt.size(256, 256)
            fillMode: Image.PreserveAspectFit
            Accessible.ignored: true
        }
    }
}
