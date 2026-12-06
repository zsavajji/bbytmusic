import bb.cascades 1.4
import bb.system 1.2
import bbmusic 1.0
import "offline.js" as Offline

// The favorites, the latest added first, from the engine's own store (`favorites`): no account
// needed. Pushed from the Library page. A song that is also downloaded shows the mark on its time.
// A tap plays the list from that row (no radio: it must work without the network).
// With `downloadId` set it lists one download (an album or playlist kept on the phone, from the
// engine's `download_tracks`) instead: same rows and Play All, but the row menu offers Add to
// Favorites, and the overflow Remove Download (and Refresh Download for a playlist).
// The creator sets navPane (and, for a download, downloadKind, downloadTitle, then downloadId)
// and then calls refresh(): the page cannot know in onCreationCompleted which list it is for.
Page {
    id: page
    property variant navPane
    property variant tracks: []
    property string favReq: ""
    property string downloadId: ""
    property string downloadTitle: ""
    property string downloadKind: ""     // "album" or "playlist"
    property string dlReq: ""            // Remove or Refresh in flight
    property string dlAction: ""
    property string saveReq: ""          // Download (save to Music) in flight
    property string checkReq: ""         // the fresh `saved` a tap on Copy into Music asks before it decides, in flight
    property string savesReq: ""         // the question of which copies are running, in flight
    property bool saving: false          // this download is being copied into Music: the action then stops it
    property bool dirty: false           // the list changed while it was being read
    property bool asked: false
    property bool failed: false
    // The engine is still waking, not down: the spinner, not the error.
    property bool waking: failed && ! engine.connected && ! engine.down

    function art(url) {
        var f = url ? thumbs.file(url, 120) : "";
        return f != "" ? f : "asset:///images/art_none.png";
    }

    function refresh() {
        if (favReq != "") {
            dirty = true;
        } else if (downloadId != "") {
            favReq = engine.request("download_tracks", {
                "id": downloadId
            });
            failed = favReq == "";
        } else {
            favReq = engine.request("favorites", {});
            failed = favReq == "";
        }
    }

    // The download's actions are on the page only for a download.
    function setupDownload() {
        page.addAction(saveToMusic, ActionBarPlacement.InOverflow);
        page.addAction(removeDownload, ActionBarPlacement.InOverflow);
        if (downloadKind == "playlist") {
            page.addAction(refreshDownload, ActionBarPlacement.InOverflow);
        }
    }

    function askSaves() {
        if (savesReq == "" && downloadId != "") {
            savesReq = engine.request("saves", {});
        }
    }

    function dlSend(action, args) {
        if (dlReq == "") {
            dlAction = action;
            dlReq = engine.request("download", args);
        }
    }

    // Keeps one song on the phone (not a list): it plays with no network once it is whole.
    function download(index) {
        Offline.toggle(tracks[index], engine, player, notice, qsTr("Making it available offline."), qsTr("Removed from Offline."), qsTr("This song is offline with an album or playlist: remove that from Offline."));
    }

    function addFavorite(index) {
        engine.request("favorite", {
            "item": tracks[index],
            "on": true
        });
    }

    function subtitleOf(t) {
        var sub = t.artist ? t.artist : "";
        if (t.album) {
            sub = sub != "" ? sub + " \u2022 " + t.album : t.album;
        }
        return sub;
    }

    function fill(result) {
        // A local copy for the loop: reading the `tracks` property converts the whole list each time.
        var items = result.items ? result.items : [];
        tracks = items;
        var rows = [];
        for (var i = 0; i < items.length; i ++) {
            var t = items[i];
            rows.push({
                "id": t.id,
                "title": t.title,
                "subtitle": subtitleOf(t),
                "durationText": t.duration_s > 0 ? player.fmt(t.duration_s * 1000) : "",
                "offline": player.isOffline(t.id),
                "thumbUrl": t.thumb ? t.thumb : "",
                "image": art(t.thumb),
                "rowType": downloadId != "" ? "dl" : "fav"
            });
        }
        rowModel.clear();
        if (rows.length > 0) {
            rowModel.append(rows);
        }
        asked = true;
    }

    function viewAlbum(index) {
        var id = tracks[index].album_id;
        if (! id) {
            notice.body = qsTr("This track has no album page.");
            notice.show();
            return;
        }
        var p = albumPage.createObject();
        p.navPane = navPane;
        p.browseId = id;
        navPane.push(p);
    }

    function shuffled() {
        var copy = tracks;      // reading the property gives a fresh array
        for (var k = copy.length - 1; k > 0; k --) {
            var j = Math.floor(Math.random() * (k + 1));
            var t = copy[k];
            copy[k] = copy[j];
            copy[j] = t;
        }
        return copy;
    }

    function unfavorite(index) {
        engine.request("favorite", {
            "id": tracks[index].id,
            "on": false
        });
    }

    // A favorite removed is dropped in place (a reload would make the list jump); a new one is
    // not in the list yet: read it again.
    function onFavorite(fields) {
        var copy = tracks;
        var at = -1;
        for (var i = 0; i < copy.length; i ++) {
            if (copy[i].id == fields.id) {
                at = i;
                break;
            }
        }
        if (! fields.on) {
            if (at >= 0) {
                copy.splice(at, 1);
                tracks = copy;
                rowModel.removeAt(at);
            }
        } else if (at < 0) {
            refresh();
        }
    }

    function onReply(id, ok, result, code, message) {
        if (id == "") {
            return;
        }
        if (id == page.favReq) {
            page.favReq = "";
            page.failed = ! ok;      // main.qml shows why
            if (ok) {
                page.fill(result);
            }
            if (page.dirty) {
                page.dirty = false;
                page.refresh();
            }
        } else if (id == page.saveReq) {
            page.saveReq = "";
            if (ok) {
                notice.body = qsTr("Copying %n song(s) into Music.", "", result.total);
                notice.show();
            }
        } else if (id == page.checkReq) {
            page.checkReq = "";
            if (ok) {
                page.decideSave(result.saved, result.total);
            }
        } else if (id == page.savesReq) {
            page.savesReq = "";
            if (ok) {
                var found = false;
                for (var i = 0; i < result.items.length; i ++) {
                    if (result.items[i].id == page.downloadId) {
                        found = true;
                    }
                }
                page.saving = found;
            }
        } else if (id == page.dlReq) {
            page.dlReq = "";
            if (ok && page.dlAction == "remove") {
                page.navPane.pop();      // the download is gone: so is its list
            } else if (ok) {
                notice.body = qsTr("Offline list refreshed.");
                notice.show();
            }
        }
    }

    // A tap on Copy into Music, with the fresh count of what is in Music: none, copy; some, ask; all, say so.
    function decideSave(saved, total) {
        if (total > 0 && saved >= total) {
            notice.body = qsTr("All %n song(s) are already in Music.", "", total);
            notice.show();
        } else if (saved > 0) {
            saveDialog.title = qsTr("Already in Music");
            saveDialog.body = qsTr("%1 of %2 songs are already in Music. Copy the other %3?").arg(saved).arg(total).arg(total - saved);
            saveDialog.show();
        } else {
            startSave();
        }
    }

    function startSave() {
        saveReq = engine.request("save", {
            "id": downloadId
        });
    }

    // The list is read when the page is made, not at every track: it would jump back to its top
    // under a finger. And once the engine is back after a drop, which also retries a failed read.
    function onEvent(name, fields) {
        if (name == "status") {
            page.refresh();
            page.askSaves();
        } else if (name == "save" && page.downloadId != "" && fields.id == page.downloadId) {
            page.saving = fields.done + fields.failed < fields.total;
        } else if (name == "favorite" && page.downloadId == "") {
            page.onFavorite(fields);
        } else if (name == "download" && page.downloadId != "" && fields.id == page.downloadId && fields.on && ! fields.track) {
            page.refresh();     // its list was read again (a song that completed: onOffline marks its row)
        }
    }

    function onOffline() {
        Offline.refresh(rowModel, player);
    }

    function onThumb(files, size) {
        if (size != 120) {
            return;
        }
        for (var i = 0; i < rowModel.size(); i ++) {
            var row = rowModel.value(i);
            var file = row.thumbUrl ? files[row.thumbUrl] : undefined;
            if (file && row.image != file) {
                row.image = file;
                rowModel.replace(i, row);
            }
        }
    }

    // Called by the NavigationPane when the page has been popped. One try each: a disconnect
    // that throws must not leave the others connected.
    function cleanup() {
        try {
            engine.reply.disconnect(page.onReply);
        } catch (e0) {
        }
        try {
            engine.event.disconnect(page.onEvent);
        } catch (e1) {
        }
        try {
            thumbs.ready.disconnect(page.onThumb);
        } catch (e2) {
        }
        try {
            player.offlineChanged.disconnect(page.onOffline);
        } catch (e3) {
        }
    }

    onCreationCompleted: {
        engine.reply.connect(page.onReply);
        engine.event.connect(page.onEvent);
        thumbs.ready.connect(page.onThumb);
        player.offlineChanged.connect(page.onOffline);
    }

    onDownloadIdChanged: {
        if (downloadId != "") {
            setupDownload();
            askSaves();
        }
    }

    // Letter shortcuts are safe here: no text field on this page.
    actions: [
        ActionItem {
            title: qsTr("Shuffle")
            imageSource: "asset:///images/ic_shuffle.png"
            ActionBar.placement: ActionBarPlacement.OnBar
            onTriggered: {
                if (page.tracks.length > 0) {
                    engine.request("play", {
                        "items": page.shuffled(),
                        "index": 0,
                        "radio": false
                    });
                }
            }
        },
        ActionItem {
            //: plays every song of the list
            title: qsTr("Play All")
            imageSource: "asset:///images/ic_play.png"
            ActionBar.placement: ActionBarPlacement.OnBar
            onTriggered: {
                if (page.tracks.length > 0) {
                    engine.request("play", {
                        "items": page.tracks,
                        "index": 0,
                        "radio": false
                    });
                }
            }
        }
    ]

    Container {
        layout: StackLayout {
        }

        ConnectionBar {
        }
        Header {
            title: page.downloadId != "" ? page.downloadTitle : qsTr("Favorites")
            subtitle: qsTr("%n track(s)", "", page.tracks.length)
        }
        Label {
            text: page.downloadId != "" ? qsTr("This list has no songs.") : qsTr("No favorites yet. Add a song from its menu.")
            multiline: true
            textStyle.textAlign: TextAlign.Center
            visible: page.asked && page.tracks.length == 0 && ! page.failed
            horizontalAlignment: HorizontalAlignment.Center
        }
        ActivityIndicator {
            running: page.waking
            visible: page.waking
            horizontalAlignment: HorizontalAlignment.Center
            preferredWidth: ui.du(8)
            preferredHeight: ui.du(8)
        }
        Container {
            visible: page.failed && ! page.waking
            horizontalAlignment: HorizontalAlignment.Center
            topPadding: ui.du(6)
            Label {
                text: qsTr("This page could not be loaded.")
                horizontalAlignment: HorizontalAlignment.Center
            }
            Button {
                text: qsTr("Retry")
                horizontalAlignment: HorizontalAlignment.Center
                onClicked: {
                    page.refresh();
                }
            }
        }
        ListView {
            id: list
            visible: ! page.failed
            layoutProperties: StackLayoutProperties {
                spaceQuota: 1
            }
            dataModel: ArrayDataModel {
                id: rowModel
            }

            // Called by the rows' context actions (list items cannot see this page's ids).
            function queueAdd(index, next) {
                engine.request("queue_add", {
                    "items": [ page.tracks[index] ],
                    "next": next
                });
            }
            function viewAlbum(index) {
                page.viewAlbum(index);
            }
            function unfavorite(index) {
                page.unfavorite(index);
            }
            function addFavorite(index) {
                page.addFavorite(index);
            }
            function download(index) {
                page.download(index);
            }
            function itemType(data, indexPath) {
                return data.rowType;
            }

            listItemComponents: [
                ListItemComponent {
                    type: "fav"
                    SongRow {
                        id: row
                        title: ListItemData.title
                        description: ListItemData.subtitle
                        status: ListItemData.durationText
                        offline: ListItemData.offline ? true : false
                        imageSource: ListItemData.image
                        contextActions: [
                            ActionSet {
                                title: ListItemData.title
                                subtitle: ListItemData.subtitle
                                ActionItem {
                                    //: puts the song right after the one playing
                                    title: qsTr("Play Next")
                                    imageSource: "asset:///images/ic_play_next.png"
                                    onTriggered: {
                                        row.ListItem.view.queueAdd(row.ListItem.indexPath[0], true);
                                    }
                                }
                                ActionItem {
                                    title: qsTr("Add to Queue")
                                    imageSource: "asset:///images/ic_add_queue.png"
                                    onTriggered: {
                                        row.ListItem.view.queueAdd(row.ListItem.indexPath[0], false);
                                    }
                                }
                                ActionItem {
                                    //: verb (keeps the song on the phone for offline play), the opposite of "Remove from Offline"
                                    title: ListItemData.offline ? qsTr("Remove from Offline") : qsTr("Make Available Offline")
                                    imageSource: ListItemData.offline ? "asset:///images/ic_clear.png" : "asset:///images/ic_offline.png"
                                    onTriggered: {
                                        row.ListItem.view.download(row.ListItem.indexPath[0]);
                                    }
                                }
                                ActionItem {
                                    title: qsTr("View Album")
                                    imageSource: "asset:///images/ic_album.png"
                                    onTriggered: {
                                        row.ListItem.view.viewAlbum(row.ListItem.indexPath[0]);
                                    }
                                }
                                ActionItem {
                                    title: qsTr("Remove from Favorites")
                                    imageSource: "asset:///images/ic_clear.png"
                                    onTriggered: {
                                        row.ListItem.view.unfavorite(row.ListItem.indexPath[0]);
                                    }
                                }
                            }
                        ]
                    }
                },
                ListItemComponent {
                    type: "dl"
                    SongRow {
                        id: dlrow
                        title: ListItemData.title
                        description: ListItemData.subtitle
                        status: ListItemData.durationText
                        offline: ListItemData.offline ? true : false
                        imageSource: ListItemData.image
                        contextActions: [
                            ActionSet {
                                title: ListItemData.title
                                subtitle: ListItemData.subtitle
                                ActionItem {
                                    //: puts the song right after the one playing
                                    title: qsTr("Play Next")
                                    imageSource: "asset:///images/ic_play_next.png"
                                    onTriggered: {
                                        dlrow.ListItem.view.queueAdd(dlrow.ListItem.indexPath[0], true);
                                    }
                                }
                                ActionItem {
                                    title: qsTr("Add to Queue")
                                    imageSource: "asset:///images/ic_add_queue.png"
                                    onTriggered: {
                                        dlrow.ListItem.view.queueAdd(dlrow.ListItem.indexPath[0], false);
                                    }
                                }
                                ActionItem {
                                    title: qsTr("View Album")
                                    imageSource: "asset:///images/ic_album.png"
                                    onTriggered: {
                                        dlrow.ListItem.view.viewAlbum(dlrow.ListItem.indexPath[0]);
                                    }
                                }
                                ActionItem {
                                    title: qsTr("Add to Favorites")
                                    imageSource: "asset:///images/ic_favorite.png"
                                    onTriggered: {
                                        dlrow.ListItem.view.addFavorite(dlrow.ListItem.indexPath[0]);
                                    }
                                }
                                ActionItem {
                                    //: verb (keeps the song on the phone for offline play), the opposite of "Remove from Offline"
                                    title: ListItemData.offline ? qsTr("Remove from Offline") : qsTr("Make Available Offline")
                                    imageSource: ListItemData.offline ? "asset:///images/ic_clear.png" : "asset:///images/ic_offline.png"
                                    onTriggered: {
                                        dlrow.ListItem.view.download(dlrow.ListItem.indexPath[0]);
                                    }
                                }
                            }
                        ]
                    }
                }
            ]

            onTriggered: {
                engine.request("play", {
                    "items": page.tracks,
                    "index": indexPath[0],
                    "radio": false
                });
            }
        }

        MiniPlayer {
            navPane: page.navPane
        }
    }

    attachedObjects: [
        SystemToast {
            id: notice
            autoUpdateEnabled: true
        },
        SystemDialog {
            id: saveDialog
            confirmButton.label: qsTr("Copy")
            cancelButton.label: qsTr("Cancel")
            onFinished: {
                if (value == SystemUiResult.ConfirmButtonSelection) {
                    page.startSave();
                }
            }
        },
        ComponentDefinition {
            id: albumPage
            source: "AlbumPage.qml"
        },
        ActionItem {
            id: saveToMusic
            //: copies the songs into the phone's Music folder; Stop Copy stops that copy
            title: page.saving ? qsTr("Stop Copy") : qsTr("Copy into Music")
            imageSource: "asset:///images/ic_download.png"
            enabled: page.saveReq == "" && page.checkReq == ""
            onTriggered: {
                if (page.saving) {
                    engine.request("save", {
                        "id": page.downloadId,
                        "stop": true
                    });
                } else {
                    page.checkReq = engine.request("saved", {
                        "id": page.downloadId
                    });
                }
            }
        },
        ActionItem {
            id: removeDownload
            title: qsTr("Remove from Offline")
            imageSource: "asset:///images/ic_clear.png"
            onTriggered: {
                page.dlSend("remove", {
                    "id": page.downloadId,
                    "on": false
                });
            }
        },
        ActionItem {
            id: refreshDownload
            //: reads the playlist's songs again
            title: qsTr("Refresh Offline")
            imageSource: "asset:///images/ic_offline.png"
            onTriggered: {
                page.dlSend("refresh", {
                    "id": page.downloadId,
                    "on": true
                });
            }
        }
    ]
}
