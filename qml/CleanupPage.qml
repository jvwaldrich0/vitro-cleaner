// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// What can be cleaned. Each thing with its size and what it means to lose it, and nothing chosen beforehand.
Item {
    id: page
    required property var app
    readonly property var desk: app.desk
    readonly property var cleanup: desk.cleanup
    readonly property var total: cleanup.total
    readonly property alias list: list
    property var open: ({ cache: true })
    readonly property var kinds: ({
        cache: { data: cleanup.caches, glyph: "folder", title: qsTr("Caches"), note: qsTr("What programs keep to be faster. It goes to the trash, and can be put back.") },
        trash: { data: cleanup.trash, glyph: "delete", title: qsTr("Trash"), note: qsTr("Deleted for good.") },
        packages: { data: cleanup.packages, glyph: "archive", title: qsTr("Old packages"), note: qsTr("Installers of older versions, needed only to go back to one. What is installed stays. Deleted for good.") },
        logs: { data: cleanup.logs, glyph: "terminal", title: qsTr("Old logs"), note: qsTr("What the system wrote before that, needed only to look into old problems. Deleted for good, together with closed files that have nothing in them.") }
    })
    readonly property var rows: {
        const out = [];
        for (const kind of ["cache", "trash", "packages", "logs"]) {
            out.push({ kind: kind, head: true });
            if (open[kind])
                for (const item of kinds[kind].data.items ?? [])
                    out.push({ kind: kind, item: item });
        }
        return out;
    }
    property real kept: 0
    onRowsChanged: Qt.callLater(() => { list.contentY = Math.max(list.originY, Math.min(kept, list.originY + list.contentHeight - list.height)); })
    function toggle(kind) {
        const next = Object.assign({}, open), head = rows.findIndex(r => r.head && r.kind === kind);
        next[kind] = !next[kind];
        open = next;
        list.currentIndex = head; // another list starts at the top
    }
    function choices(kind, at) {
        const data = kinds[kind].data;
        app.menu(data.choices.map(c => ({ name: kind === "packages" ? qsTr("Keep %n version(s) of each", "", c) : qsTr("Keep the last %n day(s)", "", c), act: () => kind === "packages" ? cleanup.setVersions(c) : cleanup.setDays(c) })), data.choices.indexOf(data.choice), at);
    }

    ListView {
        id: list
        visible: page.cleanup.looked
        enabled: !page.cleanup.busy && !page.cleanup.cleaning
        opacity: enabled ? 1 : 0.5
        Behavior on opacity { NumberAnimation { duration: Theme.calm } }
        anchors { fill: parent; rightMargin: 4; bottomMargin: bar.height + 10 }
        clip: true
        acceptedButtons: Qt.NoButton
        boundsBehavior: Flickable.StopAtBounds
        highlightFollowsCurrentItem: false
        activeFocusOnTab: true
        cacheBuffer: 400
        model: page.rows
        onModelChanged: currentIndex = 0
        onContentYChanged: if (moving) page.kept = contentY
        onMovementEnded: page.kept = contentY
        Accessible.role: Accessible.List
        Accessible.name: qsTr("What can be cleaned")
        function step(by) { currentIndex = Math.max(0, Math.min(count - 1, currentIndex + by)); positionViewAtIndex(currentIndex, ListView.Contain); page.kept = contentY; }
        Keys.onUpPressed: step(-1)
        Keys.onDownPressed: step(1)
        Keys.onSpacePressed: currentItem?.item?.flip()
        Keys.onReturnPressed: currentItem?.item?.enter()
        Keys.onPressed: event => {
            const by = { [Qt.Key_Home]: -count, [Qt.Key_End]: count, [Qt.Key_PageUp]: -8, [Qt.Key_PageDown]: 8 }[event.key];
            if (by === undefined)
                return;
            step(by);
            event.accepted = true;
        }
        delegate: Loader {
            id: cell
            required property int index
            required property var modelData
            width: list.width
            sourceComponent: modelData.head ? head : thing
            readonly property bool current: ListView.isCurrentItem && list.activeFocus
            Component { id: head; HeadRow { kind: cell.modelData.kind; current: cell.current; width: cell.width } }
            Component { id: thing; ThingRow { kind: cell.modelData.kind; one: cell.modelData.item; current: cell.current; width: cell.width; onPicked: { list.currentIndex = cell.index; list.forceActiveFocus(); } } }
        }
    }
    Thumb { list: list }

    component HeadRow: Item {
        id: head
        required property string kind
        property bool current: false
        readonly property var about: page.kinds[kind]
        readonly property var data_: about.data
        readonly property bool whole: kind === "packages" || kind === "logs"
        readonly property int count: (data_.items ?? []).length
        readonly property bool locked: whole && !page.cleanup.engine && !data_.why
        readonly property bool can: count > 0 && !locked
        readonly property bool on: whole ? page.cleanup.chosen[kind] === true : count > 0 && page.total.trashCount === data_.items.filter(i => !i.blocked).length && page.total.trashCount > 0
        function flip() { if (whole && can) page.cleanup.choose(kind, !on); else if (kind === "trash" && can) page.cleanup.chooseTrash(!on); else enter(); }
        function enter() { if (count) page.toggle(kind); }
        height: box.height + 14
        Rectangle {
            id: box
            y: 8
            width: parent.width
            height: Math.max(58, words.height + 22 + (extra.visible ? extra.height + 10 : 0))
            radius: 16
            color: over.containsMouse && head.count ? Theme.hover : Theme.card
            border.width: head.current ? 1.5 : 1
            border.color: head.current ? Theme.accent : Theme.edge
            Behavior on color { ColorAnimation { duration: Theme.quick } }
            Accessible.role: Accessible.Button
            Accessible.name: head.about.title + ", " + sum.text
            Accessible.description: note.text
            Accessible.onPressAction: head.enter()
            MouseArea { id: over; anchors.fill: parent; hoverEnabled: true; onClicked: head.enter() }
            Rectangle { x: 12; y: 11; width: 36; height: 36; radius: 12; color: Qt.alpha(Theme.accent, 0.18); Glyph { anchors.centerIn: parent; name: head.about.glyph; size: 19; color: Theme.accent } }
            Column {
                id: words
                x: 60
                y: 11
                width: parent.width - x - right.width - 20
                spacing: 2
                Text { width: parent.width; elide: Text.ElideRight; text: head.about.title; color: Theme.text; font { pixelSize: 14; weight: Font.DemiBold } }
                Text { id: note; width: parent.width; wrapMode: Text.Wrap; lineHeight: 1.1; text: head.data_.why || head.about.note; textFormat: Text.PlainText; color: head.data_.why && !head.data_.missing ? Theme.warning : Theme.dim; font.pixelSize: 12 }
            }
            Row {
                id: right
                anchors { right: parent.right; rightMargin: 12 }
                y: 15
                spacing: 8
                Text { id: sum; height: 28; verticalAlignment: Text.AlignVCenter; text: head.data_.why ? "" : page.desk.size(head.data_.bytes ?? 0); color: Theme.text; font { pixelSize: 14; weight: Font.DemiBold; features: ({ "tnum": 1 }) } }
                GlyphButton { visible: head.count > 0; glyph: "keyboard-arrow-down"; label: page.open[head.kind] ? qsTr("Hide the list") : qsTr("Show what it is"); rotation: page.open[head.kind] ? 180 : 0; Behavior on rotation { NumberAnimation { duration: Theme.calm } } onClicked: head.enter() }
                Tick { visible: head.kind !== "cache" && head.count > 0; y: 4; enabled: head.can; on: head.on; some: head.kind === "trash" && page.total.trashCount > 0; label: head.kind === "trash" ? qsTr("Everything in the trash") : head.about.title; onToggled: head.flip() }
            }
            Flow {
                id: extra
                visible: head.whole && !head.data_.why
                x: 60
                y: words.y + words.height + 10
                width: parent.width - 72
                spacing: 8
                Chip { id: pick; glyph: "settings"; implicitHeight: 26; text: head.kind === "packages" ? qsTr("Keep %n version(s) of each", "", head.data_.choice ?? 0) : qsTr("Keep the last %n day(s)", "", head.data_.choice ?? 0); onClicked: page.choices(head.kind, page.app.below(pick)) }
                Text { height: 26; verticalAlignment: Text.AlignVCenter; text: head.count ? qsTr("%n file(s)", "", head.count) + " · " + qsTr("%1 stay").arg(page.desk.size(head.data_.kept ?? 0)) : qsTr("Nothing is that old"); color: Theme.dim; font.pixelSize: 12 }
                PillButton { visible: head.locked && head.count > 0; implicitHeight: 26; glyph: "lock"; text: qsTr("Allow it…"); onClicked: page.app.allow() }
            }
        }
    }
    component ThingRow: Rectangle {
        id: thing
        required property string kind
        required property var one
        property bool current: false
        signal picked
        readonly property bool single: kind === "cache" || kind === "trash" // chosen one by one
        readonly property bool on: single && page.cleanup.chosen[one.id] === true
        function flip() { if (single && !one.blocked) page.cleanup.choose(one.id, !on); }
        function enter() { flip(); }
        height: Math.max(40, lines.height + 16)
        radius: 11
        color: on ? Qt.alpha(Theme.accent, Theme.dark ? 0.16 : 0.1) : area.containsMouse && single ? Theme.hover : "transparent"
        border.width: current ? 1.5 : 0
        border.color: Theme.accent
        MouseArea { id: area; anchors.fill: parent; hoverEnabled: true; onClicked: { thing.picked(); thing.flip(); } }
        Tick { id: tick; visible: thing.single; x: 20; anchors.verticalCenter: parent.verticalCenter; enabled: !thing.one.blocked; on: thing.on; label: thing.one.name; activeFocusOnTab: false; onToggled: thing.flip() }
        Column {
            id: lines
            anchors { left: parent.left; leftMargin: 60; right: size.left; rightMargin: 12; verticalCenter: parent.verticalCenter }
            spacing: 2
            Row {
                width: parent.width
                spacing: 6
                Text { width: Math.min(implicitWidth, parent.width - (warn.visible ? 22 : 0)); elide: Text.ElideMiddle; text: thing.one.name; textFormat: Text.PlainText; color: thing.one.blocked ? Theme.dim : Theme.text; font.pixelSize: 13 }
                Glyph { id: warn; visible: thing.one.unknown === true || thing.one.unreadable === true; size: 15; name: "warning"; color: Theme.warning }
            }
            Text { width: parent.width; visible: text !== ""; wrapMode: Text.Wrap; maximumLineCount: 3; elide: Text.ElideRight; lineHeight: 1.08; text: thing.one.blocked || [thing.one.note, thing.one.unreadable ? qsTr("Parts of it can't be read, so it's bigger than that.") : "", thing.kind === "trash" && thing.one.when ? page.desk.date(thing.one.when) : "", thing.kind === "logs" ? qsTr("From %1").arg(page.desk.date(thing.one.when)) : ""].filter(t => t).join(" · "); textFormat: Text.PlainText; color: thing.one.blocked ? Theme.warning : Theme.dim; font.pixelSize: 11 }
        }
        Text { id: size; anchors { right: see.visible ? see.left : parent.right; rightMargin: see.visible ? 6 : 16; verticalCenter: parent.verticalCenter } text: page.desk.size(thing.one.bytes); color: Theme.text; font { pixelSize: 13; features: ({ "tnum": 1 }) } }
        GlyphButton { id: see; visible: thing.single; anchors { right: parent.right; rightMargin: 8; verticalCenter: parent.verticalCenter } glyph: "open-in-new"; size: 15; activeFocusOnTab: false; label: qsTr("Look inside"); onClicked: page.cleanup.showCache(thing.one.id) }
    }

    Rectangle { // what is chosen
        id: bar
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
        visible: page.cleanup.looked
        height: 52
        radius: 16
        color: Theme.card
        border.color: Theme.edge
        Column {
            anchors { left: parent.left; leftMargin: 16; right: act.left; rightMargin: 10; verticalCenter: parent.verticalCenter }
            spacing: 1
            Text { width: parent.width; elide: Text.ElideRight; text: page.cleanup.cleaning ? qsTr("Cleaning…") : page.cleanup.busy ? qsTr("Looking…") : page.total.count ? qsTr("Chosen: %1").arg(page.desk.size(page.total.all)) : qsTr("Nothing is chosen"); color: Theme.text; font { pixelSize: 14; weight: Font.DemiBold; features: ({ "tnum": 1 }) } }
            Text { visible: text !== ""; width: parent.width; elide: Text.ElideMiddle; text: page.cleanup.cleaning ? page.cleanup.doing : page.total.count ? [page.total.caches ? qsTr("%1 to the trash").arg(page.desk.size(page.total.caches)) : "", page.total.deleted ? qsTr("%1 for good").arg(page.desk.size(page.total.deleted)) : ""].filter(t => t).join(" · ") : qsTr("Choose what may go. You see it all again before."); textFormat: Text.PlainText; color: Theme.dim; font.pixelSize: 11 }
        }
        PillButton {
            id: act
            anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
            enabled: page.cleanup.cleaning || page.total.count > 0
            primary: !page.cleanup.cleaning
            glyph: page.cleanup.cleaning ? "stop-circle" : "delete-sweep"
            text: page.cleanup.cleaning ? qsTr("Stop") : qsTr("Clean…")
            onClicked: page.cleanup.cleaning ? page.cleanup.stop() : page.app.confirm()
        }
    }
    Empty { shown: !page.cleanup.looked; glyph: "search"; text: qsTr("Looking at what can be cleaned…") }
}
