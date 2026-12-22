import QtQuick
import QtQuick.Layouts
import Conjunction.Design
import Conjunction.Controls as Controls

// Title + text + content. Centred when there is room, scrolls when there isn't.
Flickable {
    id: page
    default property alias content: body.data
    property string title: ""
    property string subtitle: ""
    property int maxWidth: 620
    property Item firstFocus: null

    clip: true
    contentWidth: width
    contentHeight: Math.max(height, column.implicitHeight + 28)
    boundsBehavior: Flickable.StopAtBounds
    interactive: contentHeight > height

    Controls.ScrollBar.vertical: Controls.ScrollBar {}

    function reveal(item) {
        if (!item || contentHeight <= height) return;
        var top = item.mapToItem(contentItem, 0, 0).y;
        if (top - 16 < contentY) contentY = Math.max(0, top - 16);
        else if (top + item.height + 16 > contentY + height)
            contentY = Math.min(contentHeight - height, top + item.height + 16 - height);
    }

    ColumnLayout {
        id: column
        width: Math.min(page.width - 56, page.maxWidth)
        x: Math.round((page.width - width) / 2)
        y: Math.max(14, Math.round((page.contentHeight - implicitHeight) / 2))
        spacing: 14

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 6
            Text {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                text: page.title
                font.family: Typography.sansDisplayFamily
                font.pixelSize: Math.round(28 * Typography.scale)
                font.weight: Font.DemiBold
                color: Theme.labelColor
                wrapMode: Text.Wrap
                Accessible.role: Accessible.Heading
                Accessible.name: text
            }
            Label {
                visible: text !== ""
                horizontalAlignment: Text.AlignHCenter
                text: page.subtitle
                color: Theme.secondaryLabelColor
            }
        }
        ColumnLayout {
            id: body
            Layout.fillWidth: true
            spacing: 10
        }
    }
}
