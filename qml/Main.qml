// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Dialogs
import QtQuick.Window

Window {
    id: window
    required property var desk // Desk
    readonly property var usage: desk.usage
    property string page: "start" // or "usage", "cleanup"
    readonly property bool awake: visibility !== Window.Minimized && visibility !== Window.Hidden
    readonly property bool filled: visibility === Window.Maximized || visibility === Window.FullScreen
    readonly property bool compact: width < 760 // the side comes over it
    readonly property int sideWidth: compact ? 0 : 222
    readonly property bool sheetOpen: [preferences, confirmation, outcome, question, picker, drawer].some(s => s.open)
    property bool hushed: false // what can't be read was seen

    flags: Qt.Window | Qt.FramelessWindowHint
    color: "transparent"
    title: (page === "cleanup" ? qsTr("Clean up") : page === "usage" && usage.folder.name ? usage.folder.name : qsTr("Disks")) + " — Vitro Cleaner"
    width: 1100
    height: 720
    minimumWidth: 340
    minimumHeight: 480
    visible: true
    onActiveChanged: if (active) desk.refresh()

    function come(path) {
        visibility === Window.Minimized ? showNormal() : show();
        raise();
        requestActivate();
        if (path === "cleanup")
            clean();
        else if (path)
            read(path);
    }
    // ---- Where it looks
    function read(path) { drawer.open = false; page = "usage"; hushed = false; usage.read(path); rest(); }
    function clean() { drawer.open = false; page = "cleanup"; if (!desk.cleanup.looked) desk.cleanup.look(); rest(); }
    function home() { page = "start"; desk.refresh(); rest(); }
    function enter(node) { usage.enter(node); rest(); }
    function up() { if (usage.crumbs.length > 1) usage.up(); rest(); }
    function refresh() { desk.refresh(); if (page === "usage") { hushed = false; usage.again(); } else if (page === "cleanup") desk.cleanup.look(); }
    function rest() { (page === "usage" ? using.item?.list : page === "cleanup" ? cleaning.item?.list : starting)?.forceActiveFocus(); }
    function toast(text, glyph, action, run) { note.show(text, glyph, action, run); }
    function menu(all, current, at) { picker.show(all, current, i => all[i].act(), at); }
    function below(item) { return item.mapToItem(null, 0, item.height + 4); }
    function pickFolder() { drawer.open = false; dialog.active = false; dialog.active = true; dialog.item.open(); }

    // ---- One thing in a folder
    function rowMenu(i, at) {
        const row = usage.rows[i];
        if (!row)
            return;
        const why = usage.refuses(i);
        menu([...(row.folder && !row.elsewhere ? [{ name: qsTr("Go into it"), glyph: "chevron-right", act: () => enter(row.node) }] : []), { name: row.folder ? qsTr("Open in the file manager") : qsTr("Show in the file manager"), glyph: "open-in-new", act: () => usage.show(i) }, { name: qsTr("Copy the path"), glyph: "content-copy", act: () => { usage.copyPath(i); toast(qsTr("The path was copied"), "content-copy"); } }, { name: qsTr("Move to the trash…"), glyph: "delete", danger: !why, off: !!why, line: true, act: () => trash(i) }], -1, at);
    }
    function trash(i) {
        const row = usage.rows[i], why = usage.refuses(i);
        if (!row || why)
            return row ? toast(why, "error") : undefined;
        const path = usage.pathOf(i);
        question.ask(qsTr("Move it to the trash?"), path + "\n" + desk.size(row.bytes) + (row.folder ? ", " + qsTr("%n file(s)", "", row.files) : ""), [{ name: qsTr("Move to the trash"), note: qsTr("It can be put back. The room is free only when the trash is emptied."), glyph: "delete", danger: true, act: () => usage.trash(i, path) }], "delete");
    }
    function confirm() { if (desk.cleanup.total.count > 0) confirmation.open = true; }
    function allow() {
        const command = "./install.sh --engine";
        question.ask(qsTr("Old packages and logs"), qsTr("They belong to the system. A small part of Vitro Cleaner deletes them, as root and only with your password. It is installed apart, once, from the folder with the source of Vitro Cleaner:\n\n%1").arg(command), [{ name: qsTr("Copy the command"), glyph: "content-copy", act: () => desk.copy(command) }], "lock");
    }
    function cannot() {
        question.ask(qsTr("%n folder(s) can't be read", "", usage.unreadableCount), usage.unreadable.slice(0, 40).join("\n") + (usage.unreadableCount > 40 ? "\n…" : ""), [{ name: qsTr("Copy the list"), glyph: "content-copy", act: () => desk.copy(usage.unreadable.join("\n")) }], "lock");
    }
    Loader {
        id: dialog
        active: false
        sourceComponent: FolderDialog { title: qsTr("Choose a folder"); onAccepted: window.read(selectedFolder.toString()) }
    }

    Component.onCompleted: { Theme.pace = desk.pace; rest(); }
    Connections {
        target: window.usage
        function onFailed(text) { window.toast(text, "error"); }
        function onTrashed(name, bytes) { window.toast(qsTr("%1 is in the trash").arg(name.length > 60 ? name.slice(0, 60) + "…" : name), "delete", qsTr("Undo"), () => window.usage.undo()); }
        function onRestored(name) { window.toast(qsTr("%1 is back").arg(name.length > 60 ? name.slice(0, 60) + "…" : name), "undo"); }
        function onBusyChanged() { if (!window.usage.busy) window.rest(); }
    }
    Connections {
        target: window.desk.cleanup
        function onDone() { window.page = "cleanup"; outcome.open = true; }
        function onFailed(text) { window.toast(text, "error"); }
        function onRestored(count) { window.toast(qsTr("%n cache(s) put back", "", count), "undo"); }
    }
    Frame { id: frame; window: window; radius: 12 }

    component Key: Shortcut { enabled: !window.sheetOpen }
    Shortcut { sequences: [StandardKey.Quit, StandardKey.Close]; onActivated: window.close() }
    Key { sequence: "Ctrl+1"; onActivated: window.home() }
    Key { sequence: "Ctrl+2"; onActivated: window.clean() }
    Key { sequence: "Ctrl+H"; onActivated: window.read(window.desk.home) }
    Key { sequences: [StandardKey.Open]; onActivated: window.pickFolder() }
    Key { sequences: [StandardKey.Refresh]; onActivated: window.refresh() }
    Key { sequences: ["Backspace", "Alt+Up", "Alt+Left"]; onActivated: if (window.page === "usage") window.up() }
    Key { sequence: "Ctrl+E"; onActivated: if (window.page === "usage" && window.usage.ready) window.usage.show(using.item.list.currentIndex) }
    Key { sequences: [StandardKey.Copy]; onActivated: if (window.page === "usage" && window.usage.ready) { window.usage.copyPath(using.item.list.currentIndex); window.toast(qsTr("The path was copied"), "content-copy"); } }
    Key { sequences: [StandardKey.Delete]; onActivated: if (window.page === "usage" && using.item.list.currentIndex >= 0) window.trash(using.item.list.currentIndex) }
    Key { sequences: [StandardKey.Undo]; onActivated: window.usage.undo() }
    Key { sequence: "Ctrl+Return"; onActivated: if (window.page === "cleanup") window.confirm() }
    Key { sequence: "Ctrl+,"; onActivated: preferences.open = true }
    Key { sequence: "Escape"; onActivated: window.usage.busy ? window.usage.stop() : window.desk.cleanup.cleaning ? window.desk.cleanup.stop() : window.rest() }

    Rectangle {
        anchors.fill: parent
        radius: window.filled ? 0 : 12
        color: Theme.glass(frame.blur)
        border.width: window.filled ? 0 : 1
        border.color: Theme.dark ? Qt.rgba(1, 1, 1, 0.13) : Qt.rgba(0, 0, 0, 0.1)
    }
    Rectangle {
        visible: !window.compact
        anchors { left: parent.left; top: parent.top; bottom: parent.bottom; margins: window.filled ? 0 : 1 }
        width: window.sideWidth - 1
        topLeftRadius: window.filled ? 0 : 11
        bottomLeftRadius: topLeftRadius
        color: Theme.side()
        Rectangle { anchors.right: parent.right; width: 1; height: parent.height; color: Theme.line }
    }
    MouseArea { // any empty spot moves the window
        anchors.fill: parent
        property point from
        onPressed: mouse => { from = Qt.point(mouse.x, mouse.y); window.rest(); }
        onPositionChanged: mouse => {
            if (pressed && Math.hypot(mouse.x - from.x, mouse.y - from.y) > 5)
                window.startSystemMove();
        }
        onDoubleClicked: mouse => {
            if (mouse.y < 48)
                window.filled ? window.showNormal() : window.showMaximized();
        }
    }
    Loader { // beside
        id: beside
        active: !window.compact
        enabled: !window.sheetOpen // or Tab would leave the sheet
        anchors { left: parent.left; leftMargin: 10; top: parent.top; topMargin: 50; bottom: parent.bottom; bottomMargin: 12 }
        width: window.sideWidth - 20
        sourceComponent: Side { app: window }
    }

    Item {
        id: main
        enabled: !window.sheetOpen
        anchors { fill: parent; leftMargin: window.sideWidth + (window.compact ? 10 : 14); rightMargin: window.compact ? 10 : 12; topMargin: 12; bottomMargin: 10 }
        Row { // where it is
            id: crumbs
            x: window.compact ? 78 : 4
            height: 30
            spacing: 0
            clip: true
            readonly property real room: tools.x - x - 8
            readonly property var all: window.page === "usage" && window.usage.ready ? window.usage.crumbs : [{ name: window.page === "cleanup" ? qsTr("Clean up") : window.page === "usage" ? window.usage.root : qsTr("Disks"), node: -1 }]
            readonly property int most: window.compact ? 1 : width_ > 700 ? 4 : 2
            readonly property real width_: main.width
            Repeater {
                model: crumbs.all.length > crumbs.most ? [Object.assign({ cut: true }, crumbs.all[crumbs.all.length - crumbs.most - 1]), ...crumbs.all.slice(-crumbs.most)] : crumbs.all
                Row {
                    id: crumb
                    required property int index
                    required property var modelData
                    readonly property bool last: modelData.node === crumbs.all[crumbs.all.length - 1].node
                    height: 30
                    Glyph { visible: crumb.index > 0; anchors.verticalCenter: parent.verticalCenter; size: 18; name: "chevron-right"; color: Theme.faint }
                    Rectangle {
                        width: label.width + 12
                        height: 30
                        radius: 9
                        color: over.containsMouse ? Theme.hover : "transparent"
                        border.width: activeFocus ? 2 : 0
                        border.color: Theme.accent
                        activeFocusOnTab: !crumb.last
                        Keys.onReturnPressed: window.enter(crumb.modelData.node)
                        Accessible.role: crumb.last ? Accessible.StaticText : Accessible.Button
                        Accessible.name: crumb.modelData.name
                        Accessible.onPressAction: if (!crumb.last) window.enter(crumb.modelData.node)
                        Text { id: label; x: 6; width: Math.min(implicitWidth, crumb.last ? crumbs.room * (crumbs.all.length > 1 ? 0.45 : 0.95) : crumbs.room / (crumbs.most + 1.5)); height: 30; verticalAlignment: Text.AlignVCenter; elide: Text.ElideMiddle; text: crumb.modelData.cut ? "…" : crumb.modelData.name; textFormat: Text.PlainText; color: crumb.last ? Theme.text : Theme.dim; font { pixelSize: window.compact ? 14 : 16; weight: crumb.last ? Font.DemiBold : Font.Normal } }
                        MouseArea { id: over; anchors.fill: parent; enabled: !crumb.last; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: window.enter(crumb.modelData.node) }
                    }
                }
            }
        }
        Row {
            id: tools
            anchors.right: parent.right
            y: 1
            spacing: 2
            GlyphButton { visible: window.compact; glyph: "hard-drive"; label: qsTr("Disks"); onClicked: drawer.open = true }
            GlyphButton { visible: window.page === "usage" && window.usage.ready && window.usage.crumbs.length > 1; glyph: "arrow-upward"; label: qsTr("The folder above"); onClicked: window.up() }
            GlyphButton { visible: window.page === "usage" && window.usage.ready; glyph: "open-in-new"; label: qsTr("Open in the file manager"); onClicked: window.usage.show(-1) }
            GlyphButton { visible: window.page !== "start"; enabled: !window.desk.cleanup.cleaning; glyph: "refresh"; label: qsTr("Read again"); onClicked: window.refresh() }
            GlyphButton { glyph: "settings"; label: qsTr("Preferences"); onClicked: preferences.open = true }
        }
        Rectangle { // what has to be known
            id: bar
            readonly property bool on: window.page === "usage" && window.usage.ready && window.usage.unreadableCount > 0 && !window.hushed
            y: 42
            width: parent.width
            height: on ? inside.height + 16 : 0
            Behavior on height { NumberAnimation { duration: Theme.calm; easing.type: Easing.OutCubic } }
            clip: true
            radius: 12
            color: Qt.alpha(Theme.warning, 0.14)
            border.width: on ? 1 : 0
            border.color: Qt.alpha(Theme.warning, 0.35)
            Accessible.role: Accessible.AlertMessage
            Accessible.name: words.text
            Glyph { x: 12; y: 10; size: 18; name: "warning"; color: Theme.warning }
            Flow {
                id: inside
                x: 40
                y: 8
                width: parent.width - 80
                spacing: 8
                Text { id: words; width: Math.min(implicitWidth, inside.width); height: Math.max(implicitHeight, 24); verticalAlignment: Text.AlignVCenter; wrapMode: Text.Wrap; text: qsTr("%n folder(s) can't be read, and what is in them isn't in the sizes.", "", window.usage.unreadableCount); color: Theme.text; font.pixelSize: 12 }
                PillButton { implicitHeight: 24; text: qsTr("Which ones"); onClicked: window.cannot() }
            }
            GlyphButton { anchors { right: parent.right; rightMargin: 6 } y: 5; glyph: "close"; label: qsTr("I saw it"); onClicked: window.hushed = true }
        }
        Item {
            anchors { fill: parent; topMargin: bar.y + bar.height + (bar.height > 0 ? 8 : 0) }
            Start { id: starting; app: window; anchors.fill: parent; visible: window.page === "start" }
            Loader { id: using; anchors.fill: parent; active: window.page === "usage" || item; visible: window.page === "usage"; sourceComponent: UsagePage { app: window } }
            Loader { id: cleaning; anchors.fill: parent; active: window.page === "cleanup" || item; visible: window.page === "cleanup"; sourceComponent: CleanupPage { app: window } }
        }
    }
    WindowButtons { x: 18; y: 17.5; window: window }

    Item { // the side over a narrow window
        id: drawer
        property bool open: false
        property real shown: open ? 1 : 0
        Behavior on shown { NumberAnimation { duration: Theme.calm; easing.type: Easing.OutCubic } }
        anchors.fill: parent
        visible: shown > 0
        z: 5
        onOpenChanged: open ? Qt.callLater(() => over.item?.forceActiveFocus()) : window.rest()
        Keys.onEscapePressed: open = false
        Connections { target: window; function onCompactChanged() { drawer.open = false; } }
        MouseArea { anchors.fill: parent; hoverEnabled: true; onClicked: drawer.open = false; onWheel: {} }
        Rectangle { anchors.fill: parent; radius: window.filled ? 0 : 12; color: Theme.dark ? Qt.rgba(0, 0, 0, 0.5) : Qt.rgba(0, 0, 0, 0.24); opacity: drawer.shown }
        Rectangle {
            x: parent.width - width * drawer.shown - 8
            y: 8
            width: 262
            height: parent.height - 16
            radius: 16
            opacity: drawer.shown
            color: Theme.sheet
            border.color: Theme.line
            MouseArea { anchors.fill: parent }
            Loader { id: over; active: drawer.visible; anchors { fill: parent; margins: 12 } sourceComponent: Side { app: window } }
        }
    }
    Toast { id: note; z: 60; lift: 66 }
    PreferencesSheet { id: preferences; app: window; z: 10 }
    ConfirmSheet { id: confirmation; app: window }
    ResultSheet { id: outcome; app: window }
    AskSheet { id: question; app: window }
    Picker { id: picker; onClosed: if (!drawer.open) window.rest() }

    Repeater { // the edges resize the window
        model: window.filled ? [] : [Qt.TopEdge, Qt.BottomEdge, Qt.LeftEdge, Qt.RightEdge, Qt.TopEdge | Qt.LeftEdge, Qt.TopEdge | Qt.RightEdge, Qt.BottomEdge | Qt.LeftEdge, Qt.BottomEdge | Qt.RightEdge]
        MouseArea {
            required property int modelData
            readonly property bool atLeft: modelData & Qt.LeftEdge
            readonly property bool atRight: modelData & Qt.RightEdge
            readonly property bool atTop: modelData & Qt.TopEdge
            readonly property bool atBottom: modelData & Qt.BottomEdge
            readonly property bool corner: (atLeft || atRight) && (atTop || atBottom)
            readonly property int thick: corner ? 10 : 5
            x: atRight ? window.width - thick : atLeft ? 0 : 10
            y: atBottom ? window.height - thick : atTop ? 0 : 10
            width: atLeft || atRight ? thick : window.width - 20
            height: atTop || atBottom ? thick : window.height - 20
            cursorShape: !corner ? (atLeft || atRight ? Qt.SizeHorCursor : Qt.SizeVerCursor) : atLeft === atTop ? Qt.SizeFDiagCursor : Qt.SizeBDiagCursor
            onPressed: window.startSystemResize(modelData)
        }
    }
}
