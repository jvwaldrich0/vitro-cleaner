// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// What was really done, and what wasn't and why.
Sheet {
    id: sheet
    required property var app
    readonly property var result: app.desk.cleanup.result
    readonly property var stayed: result.stayed ?? []
    readonly property var lines: [
        result.trashFiles ? qsTr("Trash: %1 deleted").arg(app.desk.size(result.trashBytes)) + ", " + qsTr("%n file(s)", "", result.trashFiles) : "",
        result.packagesCount ? qsTr("Old packages: %1 deleted").arg(app.desk.size(result.packagesBytes)) + ", " + qsTr("%n file(s)", "", result.packagesCount) : "",
        result.logsCount ? qsTr("Old logs: %1 deleted").arg(app.desk.size(result.logsBytes)) + ", " + qsTr("%n file(s)", "", result.logsCount) : "",
        result.movedCount ? qsTr("Caches: %1 moved to the trash. The room is free when you empty it.").arg(app.desk.size(result.moved)) : ""
    ].filter(l => l)
    readonly property bool deleted: result.trashFiles > 0 || result.packagesCount > 0 || result.logsCount > 0
    z: 40
    light: true
    glyph: result.stopped ? "stop-circle" : stayed.length ? "warning" : "check-circle"
    tint: stayed.length ? Theme.warning : Theme.good
    title: result.stopped ? qsTr("Stopped") : deleted ? qsTr("%1 more free").arg(app.desk.size(result.freed)) : lines.length ? qsTr("Moved to the trash") : qsTr("Nothing was cleaned")
    subtitle: deleted ? qsTr("Measured on the disk, before and after") : ""
    onAccepted: open = false
    onDismissed: app.rest()
    Repeater {
        model: sheet.lines
        Text { required property string modelData; width: parent.width; wrapMode: Text.Wrap; text: modelData; textFormat: Text.PlainText; color: Theme.text; font.pixelSize: 13 }
    }
    Text { visible: sheet.deleted && sheet.result.freed < 0.5 * ((sheet.result.trashBytes ?? 0) + (sheet.result.packagesBytes ?? 0) + (sheet.result.logsBytes ?? 0)); width: parent.width; wrapMode: Text.Wrap; lineHeight: 1.1; text: qsTr("Less room came back than was deleted: other programs wrote meanwhile, still have some of the files open, or a snapshot of the disk keeps them."); color: Theme.dim; font.pixelSize: 12 }
    Rectangle {
        visible: sheet.stayed.length > 0
        width: parent.width
        height: column.height + 22
        radius: 14
        color: Qt.alpha(Theme.warning, 0.12)
        border.color: Qt.alpha(Theme.warning, 0.32)
        Column {
            id: column
            x: 13
            y: 11
            width: parent.width - 26
            spacing: 6
            Text { width: parent.width; text: qsTr("What stayed, and why"); color: Theme.text; font { pixelSize: 13; weight: Font.DemiBold } }
            Repeater {
                model: sheet.stayed.slice(0, 100)
                Text { required property var modelData; width: column.width; wrapMode: Text.Wrap; text: modelData.name + ": " + modelData.why; textFormat: Text.PlainText; color: Theme.dim; font.pixelSize: 12 }
            }
        }
    }
    buttons: [
        PillButton { primary: true; text: qsTr("Done"); onClicked: sheet.dismiss() },
        PillButton { visible: sheet.result.back === true; glyph: "undo"; text: qsTr("Put the caches back"); onClicked: { sheet.dismiss(); sheet.app.desk.cleanup.putBack(); } }
    ]
}
