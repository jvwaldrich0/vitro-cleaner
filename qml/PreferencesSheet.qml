// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

Sheet {
    id: sheet
    required property var app
    readonly property bool there: app.desk.state.notices !== undefined
    glyph: "settings"
    light: true
    title: qsTr("Preferences")
    subtitle: "Vitro Cleaner " + Qt.application.version
    onAccepted: open = false
    onDismissed: app.rest()
    component Words: Text { width: parent.width; wrapMode: Text.Wrap; lineHeight: 1.12; textFormat: Text.PlainText; color: Theme.dim; font.pixelSize: 12 }
    Rectangle {
        width: parent.width
        height: inside.height + 24
        radius: 14
        color: Theme.row
        border.color: Theme.edge
        Column {
            id: inside
            x: 14
            y: 12
            width: parent.width - 28
            spacing: 8
            Item {
                width: parent.width
                height: 24
                Text { anchors { left: parent.left; right: notices.left; rightMargin: 8; verticalCenter: parent.verticalCenter } elide: Text.ElideRight; text: qsTr("Tell me when a disk is filling up"); color: Theme.text; font.pixelSize: 13 }
                Toggle { id: notices; enabled: sheet.there; anchors { right: parent.right; verticalCenter: parent.verticalCenter } label: qsTr("Tell me when a disk is filling up"); on: sheet.app.desk.state.notices === true; onToggled: on => sheet.app.desk.tell("SetNotices", [on]) }
            }
            Words { text: sheet.there ? qsTr("Once below a tenth or 10 GB, whichever is less, and once more below 3% or 2 GB. Not again until there was clearly more room.") : qsTr("The service of Vitro Cleaner isn't running, so nobody is watching the disks.") }
        }
    }
    Words { text: qsTr("Nothing is ever cleaned by itself, at a certain time or without asking.") }
    buttons: PillButton { primary: true; text: qsTr("Done"); onClicked: sheet.dismiss() }
}
