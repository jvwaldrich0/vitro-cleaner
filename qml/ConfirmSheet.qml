// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// Everything that will go, once more. Enter doesn't say yes here: only the button does.
Sheet {
    id: sheet
    required property var app
    readonly property var cleanup: app.desk.cleanup
    readonly property var total: cleanup.total
    readonly property var names: {
        const out = [], of = (data, kind) => (data.items ?? []).filter(i => cleanup.chosen[i.id]).forEach(i => out.push({ name: i.name, bytes: i.bytes, kind: kind }));
        if (!open)
            return out;
        of(cleanup.caches, "cache");
        of(cleanup.trash, "trash");
        for (const kind of ["packages", "logs"])
            if (cleanup.chosen[kind])
                out.push({ name: kind === "packages" ? qsTr("Old packages, %n file(s)", "", cleanup.packages.items.length) : qsTr("Old logs, %n file(s)", "", cleanup.logs.items.length), bytes: total[kind], kind: kind });
        return out;
    }
    z: 40
    glyph: "delete-sweep"
    tint: total.deleted > 0 ? Theme.danger : Theme.accent
    title: total.deleted > 0 ? qsTr("Clean %1?").arg(app.desk.size(total.all)) : qsTr("Move %1 to the trash?").arg(app.desk.size(total.caches))
    first: no
    onDismissed: app.rest()

    component Part: Rectangle {
        id: part
        property bool gone: false
        property string head
        property string words
        property var rows: []
        visible: rows.length > 0
        width: parent.width
        height: column.height + 22
        radius: 14
        color: gone ? Qt.alpha(Theme.danger, 0.1) : Theme.row
        border.color: gone ? Qt.alpha(Theme.danger, 0.32) : Theme.edge
        Column {
            id: column
            x: 13
            y: 11
            width: parent.width - 26
            spacing: 5
            Text { width: parent.width; wrapMode: Text.Wrap; text: part.head; color: part.gone ? Theme.danger : Theme.text; font { pixelSize: 13; weight: Font.DemiBold } }
            Text { width: parent.width; wrapMode: Text.Wrap; lineHeight: 1.1; text: part.words; color: Theme.dim; font.pixelSize: 12 }
            Repeater {
                model: part.rows.slice(0, 200)
                Item {
                    id: line
                    required property var modelData
                    width: column.width
                    height: 19
                    Text { anchors { left: parent.left; right: bytes.left; rightMargin: 10 } elide: Text.ElideMiddle; text: line.modelData.name; textFormat: Text.PlainText; color: Theme.text; font.pixelSize: 12 }
                    Text { id: bytes; anchors.right: parent.right; text: sheet.app.desk.size(line.modelData.bytes); color: Theme.dim; font { pixelSize: 12; features: ({ "tnum": 1 }) } }
                }
            }
            Text { visible: part.rows.length > 200; text: qsTr("and %1 more").arg(sheet.app.desk.number(part.rows.length - 200)); color: Theme.dim; font.pixelSize: 12 }
        }
    }
    Part { gone: true; rows: sheet.names.filter(n => n.kind !== "cache"); head: qsTr("%1 deleted for good").arg(sheet.app.desk.size(sheet.total.deleted)); words: qsTr("This can't be undone.") + (sheet.total.packages || sheet.total.logs ? " " + qsTr("For the packages and logs, the system asks for your password.") : "") }
    Part { rows: sheet.names.filter(n => n.kind === "cache"); head: qsTr("%1 moved to the trash").arg(sheet.app.desk.size(sheet.total.caches)); words: qsTr("It can be put back. The room is free only when the trash is emptied.") }
    buttons: [
        PillButton { primary: true; danger: sheet.total.deleted > 0; glyph: "delete-sweep"; text: sheet.total.deleted > 0 ? (sheet.total.caches ? qsTr("Clean") : qsTr("Delete for good")) : qsTr("Move to the trash"); onClicked: { sheet.open = false; sheet.app.rest(); sheet.cleanup.clean(); } },
        PillButton { id: no; text: qsTr("Cancel"); onClicked: sheet.dismiss() }
    ]
}
