// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// Where to look: what can be cleaned, the disks, and folders.
Flickable {
    id: side
    required property var app
    readonly property var disks: app.desk.disks
    contentHeight: all.height
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    interactive: contentHeight > height

    component Row_: Rectangle {
        id: row
        property string glyph
        property string name
        property bool on: false
        signal clicked
        width: all.width
        height: 34
        radius: 10
        color: on ? Qt.alpha(Theme.accent, Theme.dark ? 0.26 : 0.18) : area.containsMouse ? Theme.hover : "transparent"
        border.width: activeFocus ? 2 : 0
        border.color: Theme.accent
        activeFocusOnTab: true
        Accessible.role: Accessible.Button
        Accessible.name: name
        Accessible.selected: on
        Accessible.onPressAction: clicked()
        Keys.onSpacePressed: clicked()
        Keys.onReturnPressed: clicked()
        Glyph { x: 9; y: 9; size: 16; name: row.glyph; color: row.on ? Theme.accent : Theme.dim }
        Text { x: 34; width: parent.width - 44; height: 34; verticalAlignment: Text.AlignVCenter; elide: Text.ElideMiddle; text: row.name; textFormat: Text.PlainText; color: Theme.text; font.pixelSize: 13 }
        MouseArea { id: area; anchors.fill: parent; hoverEnabled: true; onClicked: row.clicked() }
    }
    component Head: Text { width: all.width; height: 34; leftPadding: 10; bottomPadding: 6; verticalAlignment: Text.AlignBottom; elide: Text.ElideRight; color: Theme.dim; font { pixelSize: 11; weight: Font.DemiBold } }

    Column {
        id: all
        width: side.width
        spacing: 2
        Row_ { glyph: "delete-sweep"; name: qsTr("Clean up"); on: side.app.page === "cleanup"; onClicked: side.app.clean() }
        Head { text: qsTr("What takes the room") }
        Row_ { visible: side.app.desk.home !== ""; glyph: "house"; name: qsTr("Your home folder"); on: side.app.page === "usage" && side.app.usage.root === side.app.desk.home; onClicked: side.app.read(side.app.desk.home) }
        Repeater {
            model: side.disks
            Row_ {
                id: disk
                required property var modelData
                height: 58
                glyph: modelData.removable ? "usb" : "hard-drive"
                name: modelData.name
                Accessible.description: free.text
                on: side.app.page === "usage" && side.app.usage.root === modelData.path
                onClicked: side.app.read(modelData.path)
                Meter { x: 34; y: 32; width: parent.width - 46; height: 4; part: disk.modelData.used / Math.max(1, disk.modelData.size); level: disk.modelData.level }
                Text { id: free; x: 34; y: 39; width: parent.width - 44; elide: Text.ElideRight; text: disk.modelData.readOnly ? qsTr("Read only") : qsTr("%1 free").arg(side.app.desk.size(disk.modelData.free)); textFormat: Text.PlainText; color: disk.modelData.level === 2 ? Theme.danger : disk.modelData.level === 1 ? Theme.warning : Theme.dim; font { pixelSize: 11; features: ({ "tnum": 1 }) } }
            }
        }
        Row_ { glyph: "folder-open"; name: qsTr("Another folder…"); onClicked: side.app.pickFolder() }
    }
}
