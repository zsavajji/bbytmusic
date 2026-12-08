import bb.cascades 1.4
import bb.system 1.2
import bbmusic 1.0
import "offline.js" as Offline
import "queue.js" as Q

// The queue under Now Playing's up-next view (the user, 2026-12-08, after the stock player): QueuePage's
// list without the rearrange mode, the sort, the shuffle and the page's chrome. A tap jumps; a long
// press offers Play Next, Favorites, Offline and Remove. Made on the first tap on the artwork
// (NowPlayingPage's ControlDelegate); the page calls cleanup() when it goes.
Container {
    id: up
    property variant tracks: []
    property int marked: -1         // the row currently shown as playing
    property string queueId: ""
    layout: StackLayout {
    }

    function esc(s) {
        return s.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;");
    }

    function art(url) {
        var f = url ? thumbs.file(url, 120) : "";
        return f != "" ? f : "asset:///images/art_none.png";
    }

    function entry(t, current) {
        var sub = t.artist ? t.artist : "";
        if (t.album) {
            sub = sub != "" ? sub + " • " + t.album : t.album;
        }
        var off = player.isOffline(t.id);
        var time = t.duration_s > 0 ? player.fmt(t.duration_s * 1000) : "";
        return {
            "id": t.id,
            "off": off,         // the song's real state, to see in onOffline whether the row is stale
            "offline": off,
            "current": current,
            "title": current ? "<html><span style='color:#ff4e45'>" + esc(t.title) + "</span></html>" : t.title,
            "subtitle": sub,
            //: shown on the row of the song that is playing now
            "status": current ? qsTr("Playing") : time,
            "thumbUrl": t.thumb ? t.thumb : "",
            "image": art(t.thumb)
        };
    }

    function rebuild(items) {
        var rows = [];
        marked = player.index;
        for (var i = 0; i < items.length; i ++) {
            rows.push(entry(items[i], i == marked));
        }
        queueModel.clear();
        if (rows.length > 0) {
            queueModel.append(rows);
        }
        tracks = items;
        if (marked > 0) {
            list.scrollToItem([ marked ], ScrollAnimation.None);
        }
    }

    // The row the model shows as playing, or -1.
    function currentRow() {
        for (var m = 0; m < queueModel.size(); m ++) {
            if (queueModel.value(m).current) {
                return m;
            }
        }
        return -1;
    }

    // The engine's queue. A full rebuild puts the list back at the playing row, so the small
    // changes are applied in place (queue.js: diff).
    function fill(result) {
        var items = result.items ? result.items : [];
        var change = Q.diff(tracks, items);
        if (change.op == "rebuild") {
            rebuild(items);
            return;
        }
        if (change.op == "append") {
            var rows = [];
            for (var i = change.from; i < items.length; i ++) {
                rows.push(entry(items[i], false));
            }
            queueModel.append(rows);
        } else if (change.op == "remove") {
            queueModel.removeAt(change.at);
            marked = currentRow();
        }
        tracks = items;
        mark();
    }

    function refresh() {
        queueId = engine.request("queue", {});
    }

    // The current track moved without the queue changing: re-mark two rows, keep the scroll.
    function mark() {
        var items = tracks;
        if (marked == player.index || items.length != queueModel.size()) {
            return;
        }
        var old = marked;
        marked = player.index;
        if (old >= 0 && old < items.length) {
            queueModel.replace(old, entry(items[old], false));
        }
        if (marked >= 0 && marked < items.length) {
            queueModel.replace(marked, entry(items[marked], true));
        }
    }

    function onEvent(name, fields) {
        if (name == "queue") {
            up.refresh();
        } else if (name == "queue_snapshot") {
            up.fill(fields);
        }
    }

    function onReply(id, ok, result, code, message) {
        if (ok && id != "" && id == up.queueId) {
            up.queueId = "";
            up.fill(result);
        }
    }

    // ponytail: every row is looked at for each thumbnail that arrives; an index by url if a
    // queue of hundreds ever stutters.
    function onThumb(files, size) {
        if (size != 120) {
            return;
        }
        for (var i = 0; i < queueModel.size(); i ++) {
            var row = queueModel.value(i);
            var file = row.thumbUrl ? files[row.thumbUrl] : undefined;
            if (file && row.image != file) {
                row.image = file;
                queueModel.replace(i, row);
            }
        }
    }

    // Downloads came or went: the rows whose mark changed, in place.
    function onOffline() {
        var items = tracks;
        if (items.length != queueModel.size()) {
            return;
        }
        for (var i = 0; i < items.length; i ++) {
            if (queueModel.value(i).off != player.isOffline(items[i].id)) {
                queueModel.replace(i, entry(items[i], i == marked));
            }
        }
    }

    // Keeps one song on the phone (not a list): it plays with no network once it is whole.
    function download(index) {
        Offline.toggle(tracks[index], engine, player, notice, qsTr("Making it available offline."), qsTr("Removed from Offline."), qsTr("This song is offline with an album or playlist: remove that from Offline."));
    }

    // Called by NowPlayingPage when it leaves.
    // One try each: a disconnect that throws must not leave the others connected.
    function cleanup() {
        try {
            engine.event.disconnect(up.onEvent);
        } catch (e0) {
        }
        try {
            engine.reply.disconnect(up.onReply);
        } catch (e1) {
        }
        try {
            thumbs.ready.disconnect(up.onThumb);
        } catch (e2) {
        }
        try {
            player.changed.disconnect(up.mark);
        } catch (e3) {
        }
        try {
            player.offlineChanged.disconnect(up.onOffline);
        } catch (e4) {
        }
    }

    onCreationCompleted: {
        engine.event.connect(up.onEvent);
        engine.reply.connect(up.onReply);
        thumbs.ready.connect(up.onThumb);
        player.changed.connect(up.mark);
        player.offlineChanged.connect(up.onOffline);
        if (engine.connected) {
            up.refresh();
        }
    }

    ListView {
        id: list
        layoutProperties: StackLayoutProperties {
            spaceQuota: 1
        }
        dataModel: ArrayDataModel {
            id: queueModel
        }

        // Called by the rows' context actions (list items cannot see this control's ids).
        function remove(index) {
            engine.request("queue_remove", {
                "index": index
            });
        }
        function favorite(index) {
            engine.request("favorite", {
                "item": up.tracks[index],
                "on": true
            });
        }
        function download(index) {
            up.download(index);
        }
        // Right after the current track; "to" is the index the row ends up at.
        function playNext(index) {
            var cur = player.index;
            if (index == cur) {
                return;
            }
            engine.request("queue_move", {
                "from": index,
                "to": Q.nextSlot(index, cur)
            });
        }

        listItemComponents: ListItemComponent {
            SongRow {
                id: row
                title: ListItemData.title
                description: ListItemData.subtitle
                status: ListItemData.status
                offline: ListItemData.offline ? true : false
                imageSource: ListItemData.image
                textFormat: TextFormat.Auto
                contextActions: [
                    ActionSet {
                        title: ListItemData.subtitle
                        ActionItem {
                            //: puts the song right after the one playing
                            title: qsTr("Play Next")
                            imageSource: "asset:///images/ic_play_next.png"
                            onTriggered: {
                                row.ListItem.view.playNext(row.ListItem.indexPath[0]);
                            }
                        }
                        ActionItem {
                            title: qsTr("Add to Favorites")
                            imageSource: "asset:///images/ic_favorite.png"
                            onTriggered: {
                                row.ListItem.view.favorite(row.ListItem.indexPath[0]);
                            }
                        }
                        ActionItem {
                            //: verb (keeps the song on the phone for offline play), the opposite of "Remove from Offline"
                            title: ListItemData.off ? qsTr("Remove from Offline") : qsTr("Make Available Offline")
                            imageSource: ListItemData.off ? "asset:///images/ic_clear.png" : "asset:///images/ic_offline.png"
                            onTriggered: {
                                row.ListItem.view.download(row.ListItem.indexPath[0]);
                            }
                        }
                        DeleteActionItem {
                            //: removes the song from the queue
                            title: qsTr("Remove")
                            onTriggered: {
                                row.ListItem.view.remove(row.ListItem.indexPath[0]);
                            }
                        }
                    }
                ]
            }
        }

        onTriggered: {
            engine.request("jump", {
                "index": indexPath[0]
            });
        }
    }

    attachedObjects: [
        SystemToast {
            id: notice
            autoUpdateEnabled: true
        }
    ]
}
