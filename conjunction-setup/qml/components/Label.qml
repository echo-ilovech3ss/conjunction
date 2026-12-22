import QtQuick
import QtQuick.Layouts
import Conjunction.Design

Text {
    Layout.fillWidth: true
    font: Typography.title3
    color: Theme.labelColor
    wrapMode: Text.Wrap
    lineHeight: 1.15
    Accessible.role: Accessible.StaticText
    Accessible.name: text
}
