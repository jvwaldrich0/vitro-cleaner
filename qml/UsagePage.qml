// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// What takes the room in a folder: rings to go into, and the same as a list.
Item {
    id: page
    required property var app
    readonly property var usage: app.usage
    readonly property var desk: app.desk
    readonly property bool beside: width > 620
    readonly property alias list: list
    readonly property bool reading: usage.busy
    readonly property var row: usage.rows[list.currentIndex] ?? null
    function restart() { grow.restart(); }

    Item { // the rings
        id: chart
        visible: page.usage.ready
        width: page.beside ? Math.min(page.width * 0.5, page.height, 520) : page.width
        height: page.beside ? page.height : Math.min(page.width, page.height * 0.42)
        Rings {
            id: rings
            anchors.centerIn: parent
            width: Math.min(parent.width, parent.height) - 8
            height: width
            usage: page.usage
            dark: Theme.dark
            quiet: Theme.dark ? "#7c7c84" : "#9a9aa2"
            Accessible.role: Accessible.Chart
            Accessible.name: qsTr("The folders of %1, by size. The list has the same.").arg(page.usage.folder.name ?? "")
            NumberAnimation on shown { id: grow; from: 0; to: 1; duration: Theme.pace > 0 ? 420 * Theme.pace : 1; easing.type: Easing.OutCubic }
            MouseArea {
                anchors.fill: parent
                hoverEnabled: true
                acceptedButtons: Qt.LeftButton | Qt.BackButton
                cursorShape: rings.hovered >= 0 || rings.middle(mouseX, mouseY) && page.usage.crumbs.length > 1 ? Qt.PointingHandCursor : Qt.ArrowCursor
                onPositionChanged: mouse => { rings.hovered = rings.at(mouse.x, mouse.y); }
                onExited: rings.hovered = -1
                onClicked: mouse => {
                    const node = rings.at(mouse.x, mouse.y);
                    if (mouse.button === Qt.BackButton || rings.middle(mouse.x, mouse.y))
                        page.app.up();
                    else if (node >= 0)
                        page.app.enter(node);
                }
            }
        }
        Column { // in the middle
            anchors.centerIn: parent
            width: rings.width * 0.32
            spacing: 2
            readonly property bool over: rings.hovered >= 0
            Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideMiddle; maximumLineCount: 1; text: parent.over ? page.usage.describe(rings.hovered) : page.usage.folder.name ?? ""; textFormat: Text.PlainText; color: Theme.dim; font.pixelSize: 12 }
            Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; fontSizeMode: Text.HorizontalFit; minimumPixelSize: 11; text: page.desk.size(parent.over ? page.usage.sizeOf(rings.hovered) : page.usage.folder.bytes ?? 0); color: Theme.text; font { pixelSize: Math.max(14, Math.min(26, rings.width * 0.065)); weight: Font.DemiBold } }
            Text { visible: !parent.over && rings.width > 240; width: parent.width; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight; text: qsTr("%n file(s)", "", page.usage.folder.files ?? 0); color: Theme.dim; font.pixelSize: 11 }
        }
    }

    ListView {
        id: list
        visible: page.usage.ready
        anchors { left: page.beside ? chart.right : parent.left; leftMargin: page.beside ? 16 : 0; right: parent.right; rightMargin: 4; top: page.beside ? parent.top : chart.bottom; topMargin: page.beside ? 0 : 8; bottom: parent.bottom }
        clip: true
        reuseItems: true
        acceptedButtons: Qt.NoButton
        boundsBehavior: Flickable.StopAtBounds
        highlightFollowsCurrentItem: false
        currentIndex: -1
        activeFocusOnTab: true
        model: page.usage.rows
        onModelChanged: { currentIndex = -1; contentY = originY; }
        Accessible.role: Accessible.List
        Accessible.name: qsTr("What is in this folder, the biggest first")
        function step(by) { currentIndex = Math.max(0, Math.min(count - 1, currentIndex + by)); positionViewAtIndex(currentIndex, ListView.Contain); }
        Keys.onUpPressed: step(-1)
        Keys.onDownPressed: step(1)
        Keys.onPressed: event => {
            if (event.key === Qt.Key_PageDown || event.key === Qt.Key_PageUp)
                step((event.key === Qt.Key_PageDown ? 1 : -1) * Math.max(1, Math.floor(height / 44)));
            else if (event.key === Qt.Key_Home || event.key === Qt.Key_End)
                step(event.key === Qt.Key_End ? count : -count);
            else if (event.key === Qt.Key_Menu && page.row)
                page.app.rowMenu(currentIndex, currentItem.mapToItem(null, 40, 36));
            else
                return;
            event.accepted = true;
        }
        Keys.onReturnPressed: open(currentIndex)
        Keys.onEnterPressed: open(currentIndex)
        Keys.onRightPressed: open(currentIndex)
        Keys.onLeftPressed: page.app.up()
        function open(i) { const row = page.usage.rows[i]; if (row?.folder && !row.elsewhere) page.app.enter(row.node); }
        delegate: Rectangle {
            id: row
            required property int index
            required property var modelData
            readonly property bool current: ListView.isCurrentItem
            readonly property string note: [modelData.elsewhere ? qsTr("Another disk is mounted here") : modelData.unreadable ? qsTr("Can't be read, so its size isn't known") : modelData.inside ? qsTr("Parts of it can't be read") : "", modelData.link ? qsTr("Link, not followed") : "", modelData.shared ? qsTr("Has other names too, counted once") : ""].filter(t => t).join(" · ")
            width: list.width
            height: 44
            radius: 11
            color: current ? Qt.alpha(Theme.accent, Theme.dark ? 0.24 : 0.16) : area.containsMouse || rings.hovered >= 0 && rings.hovered === modelData.node ? Theme.hover : "transparent"
            border.width: current && list.activeFocus ? 1.5 : 0
            border.color: Theme.accent
            Accessible.role: Accessible.ListItem
            Accessible.name: modelData.name + ", " + size.text + (note ? ", " + note : "")
            Accessible.onPressAction: list.open(index)
            Glyph { x: 10; anchors.verticalCenter: parent.verticalCenter; size: 17; name: row.modelData.folder ? "folder" : row.modelData.link ? "link" : "description"; color: row.modelData.color >= 0 ? rings.colors[row.modelData.color] : Theme.dim }
            Text { id: name; anchors { left: parent.left; leftMargin: 38; right: size.left; rightMargin: 10 } y: 6; elide: Text.ElideMiddle; text: row.modelData.name; textFormat: Text.PlainText; color: Theme.text; font.pixelSize: 13 }
            Rectangle { x: 38; y: 29; width: size.x - 48; height: 4; radius: 2; color: Theme.track; visible: row.note === ""
                Rectangle { width: Math.max(2, parent.width * row.modelData.share); height: 4; radius: 2; color: row.modelData.color >= 0 ? rings.colors[row.modelData.color] : Theme.faint } }
            Text { visible: row.note !== ""; x: 38; y: 24; width: size.x - 48; elide: Text.ElideRight; text: row.note; color: row.modelData.unreadable || row.modelData.inside ? Theme.warning : Theme.dim; font.pixelSize: 11 }
            Text { id: size; anchors { right: more.left; rightMargin: 6; verticalCenter: parent.verticalCenter } text: row.modelData.elsewhere || row.modelData.unreadable && !row.modelData.files ? "?" : page.desk.size(row.modelData.bytes); color: Theme.text; font { pixelSize: 13; features: ({ "tnum": 1 }) } }
            MouseArea {
                id: area
                anchors.fill: parent
                hoverEnabled: true
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                onContainsMouseChanged: rings.hovered = containsMouse ? row.modelData.node : -1
                onClicked: mouse => {
                    list.currentIndex = row.index;
                    list.forceActiveFocus();
                    if (mouse.button === Qt.RightButton)
                        page.app.rowMenu(row.index, mapToItem(null, mouse.x, mouse.y));
                    else
                        list.open(row.index);
                }
            }
            GlyphButton { id: more; anchors { right: parent.right; rightMargin: 4; verticalCenter: parent.verticalCenter } glyph: "more-horiz"; activeFocusOnTab: false; label: qsTr("What can be done with %1").arg(row.modelData.name.length > 40 ? row.modelData.name.slice(0, 40) + "…" : row.modelData.name); onClicked: { list.currentIndex = row.index; page.app.rowMenu(row.index, mapToItem(null, 0, height + 2)); } }
        }
        footer: Text { visible: text !== ""; height: visible ? 34 : 0; width: list.width; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter; text: page.usage.rest.count > 0 ? qsTr("and %1 smaller ones, %2").arg(page.desk.number(page.usage.rest.count)).arg(page.desk.size(page.usage.rest.bytes)) : ""; color: Theme.dim; font.pixelSize: 12 }
    }
    Thumb { list: list }
    Empty { shown: page.usage.ready && !list.count; glyph: "folder-open"; text: qsTr("There is nothing in this folder") }

    Column { // while it reads
        visible: opacity > 0
        opacity: page.reading ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Theme.calm } }
        anchors.centerIn: parent
        width: Math.min(420, parent.width - 24)
        spacing: 12
        Item {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 92
            height: 92
            Rectangle { anchors.fill: parent; radius: 46; color: "transparent"; border.width: 7; border.color: Theme.track }
            Item {
                anchors.fill: parent
                RotationAnimation on rotation { running: page.reading && Theme.pace > 0 && page.app.awake; loops: Animation.Infinite; from: 0; to: 360; duration: 1400 }
                Rectangle { x: 40; width: 12; height: 12; y: -2.5; radius: 6; color: Theme.accent }
            }
            Glyph { anchors.centerIn: parent; size: 30; name: "hard-drive"; color: Theme.dim }
        }
        Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; text: page.desk.size(page.usage.progress.bytes); color: Theme.text; font { pixelSize: 28; weight: Font.DemiBold; features: ({ "tnum": 1 }) } }
        Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; text: qsTr("%1 files so far").arg(page.desk.number(page.usage.progress.files)); color: Theme.dim; font { pixelSize: 13; features: ({ "tnum": 1 }) } }
        Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideMiddle; text: page.usage.progress.where || " "; textFormat: Text.PlainText; color: Theme.faint; font.pixelSize: 11 }
        PillButton { anchors.horizontalCenter: parent.horizontalCenter; glyph: "stop-circle"; text: qsTr("Stop"); onClicked: page.usage.stop() }
    }
    Empty { shown: !page.reading && !page.usage.ready; glyph: page.usage.stopped ? "stop-circle" : "error"; text: page.usage.stopped ? qsTr("Stopped. A part of the sizes would be wrong, so none is shown.") : qsTr("This folder can't be read: %1").arg(page.usage.problem) }
}
