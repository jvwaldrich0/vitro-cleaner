// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// The disks, before anything was read.
Flickable {
    id: start
    required property var app
    contentHeight: all.height + 20
    clip: contentHeight > height
    interactive: clip
    boundsBehavior: Flickable.StopAtBounds
    component Card: Rectangle {
        id: card
        property string glyph
        property string name
        property string note
        property var disk: null
        signal clicked
        property int columns: all.columns
        width: columns > 1 ? Math.floor((all.width - all.spacing * (columns - 1)) / columns) : all.width
        height: disk ? 118 : 72
        radius: 18
        color: area.containsMouse ? Theme.hover : Theme.card
        border.width: activeFocus ? 2 : 1
        border.color: activeFocus ? Theme.accent : Theme.edge
        scale: area.pressed ? 0.985 : 1
        Behavior on scale { NumberAnimation { duration: Theme.quick } }
        Behavior on color { ColorAnimation { duration: Theme.quick } }
        activeFocusOnTab: true
        Accessible.role: Accessible.Button
        Accessible.name: name
        Accessible.description: note
        Accessible.onPressAction: clicked()
        Keys.onReturnPressed: clicked()
        Keys.onSpacePressed: clicked()
        Rectangle { x: 16; y: 16; width: 40; height: 40; radius: 13; color: Qt.alpha(Theme.accent, 0.2); Glyph { anchors.centerIn: parent; name: card.glyph; size: 21; color: Theme.accent } }
        Text { x: 70; y: 17; width: parent.width - 86; elide: Text.ElideMiddle; text: card.name; textFormat: Text.PlainText; color: Theme.text; font { pixelSize: 15; weight: Font.DemiBold } }
        Text { x: 70; y: 38; width: parent.width - 86; elide: Text.ElideRight; text: card.note; textFormat: Text.PlainText; color: card.disk && card.disk.level === 2 ? Theme.danger : card.disk && card.disk.level === 1 ? Theme.warning : Theme.dim; font { pixelSize: 12; features: ({ "tnum": 1 }) } }
        Meter { visible: !!card.disk; x: 16; y: 76; width: parent.width - 32; height: 10; part: card.disk ? card.disk.used / Math.max(1, card.disk.size) : 0; level: card.disk?.level ?? 0 }
        Text { visible: !!card.disk; x: 16; y: 93; text: card.disk ? qsTr("%1 used").arg(start.app.desk.size(card.disk.used)) : ""; color: Theme.dim; font { pixelSize: 11; features: ({ "tnum": 1 }) } }
        MouseArea { id: area; anchors.fill: parent; hoverEnabled: true; onClicked: card.clicked() }
    }
    Column {
        id: all
        readonly property int columns: width > 620 ? 2 : 1
        width: parent.width
        spacing: 12
        Flow {
            width: parent.width
            spacing: 12
            Repeater {
                model: start.app.desk.disks
                Card {
                    required property var modelData
                    disk: modelData
                    glyph: modelData.removable ? "usb" : "hard-drive"
                    name: modelData.name
                    note: modelData.readOnly ? qsTr("Read only, %1").arg(start.app.desk.size(modelData.size)) : qsTr("%1 free of %2").arg(start.app.desk.size(modelData.free)).arg(start.app.desk.size(modelData.size))
                    onClicked: start.app.read(modelData.path)
                }
            }
        }
        Flow {
            width: parent.width
            spacing: 12
            component Small: Card { columns: all.columns > 1 ? 3 : 1 }
            Small { glyph: "delete-sweep"; name: qsTr("Clean up"); note: qsTr("Caches, trash, packages, logs"); onClicked: start.app.clean() }
            Small { visible: start.app.desk.home !== ""; glyph: "house"; name: qsTr("Your home folder"); note: qsTr("What takes the room in it"); onClicked: start.app.read(start.app.desk.home) }
            Small { glyph: "folder-open"; name: qsTr("Another folder…"); note: qsTr("On any disk"); onClicked: start.app.pickFolder() }
        }
    }
    Thumb { list: start }
}
