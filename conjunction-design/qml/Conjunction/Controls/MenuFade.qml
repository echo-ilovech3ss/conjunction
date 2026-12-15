import QtQuick
import QtQuick.Templates as T
import Conjunction.Design

// Qt ignores popup() during a Menu exit transition. Close immediately and
// keep only the visuals in the overlay until the fade ends or the menu reopens.
Item {
    id: root
    required property T.Popup popup

    parent: fade.running ? popup.T.Overlay.overlay : null
    visible: fade.running
    enabled: false
    width: popup.width
    height: popup.height
    z: popup.z

    NumberAnimation on opacity {
        id: fade
        running: false
        from: 1
        to: 0
        duration: Motion.duration(Motion.menuClose)
        easing.type: Easing.InOutSine
    }

    states: State {
        when: fade.running
        ParentChange { target: root.popup.background; parent: root }
        ParentChange { target: root.popup.contentItem; parent: root }
    }

    Connections {
        target: root.popup
        function onAboutToHide() {
            const overlay = root.popup.T.Overlay.overlay
            const body = root.popup.contentItem
            if (!body || !body.parent || !overlay)
                return
            const pos = body.parent.mapToItem(overlay, 0, 0)
            root.x = pos.x
            root.y = pos.y
            fade.restart()
        }
        function onAboutToShow() { fade.stop() }
    }
}
