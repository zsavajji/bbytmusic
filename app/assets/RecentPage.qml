import bb.cascades 1.4
import bb.system 1.2
import bbmusic 1.0
import "offline.js" as Offline

// What was listened to, the latest first, from the engine's own history (`history`): the
// "Recently Played" of YTMusicWP's library, with no account needed. Pushed from the top of Home.
// A tap plays the track with its radio; Play All plays the list as it stands.
Page {
    id: page
    property variant navPane
    property variant tracks: []
    property string historyReq: ""
    property bool asked: false
    property bool failed: false
    // The engine is still waking, not down: the spinner, not the error.
    property bool waking: failed && ! engine.connected && ! engine.down

    function art(url) {
        var f = url ? thumbs.file(url, 120) : "";
        return f != "" ? f : "asset:///images/art_none.png";
    }

    function refresh() {
        if (historyReq == "") {
            historyReq = engine.request("history", {
                "limit": 100
            });
            failed = historyReq == "";
        }
    }

    function fill(result) {
        // A local copy for the loop: reading the `tracks` property converts the whole list each time.
        var items = result.items ? result.items : [];
        tracks = items;
        var rows = [];
        for (var i = 0; i < items.length; i ++) {
            var t = items[i];
            var sub = t.artist ? t.artist : "";
            if (t.album) {
                sub = sub != "" ? sub + " • " + t.album : t.album;
            }
            rows.push({
                "id": t.id,
                "title": t.title,
                "subtitle": sub,
                "durationText": t.duration_s > 0 ? player.fmt(t.duration_s * 1000) : "",
                "offline": player.isOffline(t.id),
                "thumbUrl": t.thumb ? t.thumb : "",
                "image": art(t.thumb)
            });
        }
        rowModel.clear();
        if (rows.length > 0) {
            rowModel.append(rows);
        }
        asked = true;
    }

    // Keeps one song on the phone (not a list): it plays with no network once it is whole.
    function download(index) {
        Offline.toggle(tracks[index], engine, player, notice, qsTr("Making it available offline."), qsTr("Removed from Offline."), qsTr("This song is offline with an album or playlist: remove that from Offline."));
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

    function onReply(id, ok, result, code, message) {
        if (id != "" && id == page.historyReq) {
            page.historyReq = "";
            page.failed = ! ok;      // main.qml shows why
            if (ok) {
                page.fill(result);
            }
        }
    }

    // The list is read when the page is made, not at every track: it would jump back to its top
    // under a finger. And once the engine is back after a drop, which also retries a failed read.
    function onEvent(name, fields) {
        if (name == "status") {
            page.refresh();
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
        page.refresh();
    }

    // Letter shortcuts are safe here: no text field on this page.
    actions: [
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
            title: qsTr("Recently played")
            subtitle: qsTr("%n track(s)", "", page.tracks.length)
        }
        Label {
            text: qsTr("Nothing yet. What you listen to shows up here.")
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
            function favorite(index) {
                engine.request("favorite", {
                    "item": page.tracks[index],
                    "on": true
                });
            }
            function download(index) {
                page.download(index);
            }
            function viewAlbum(index) {
                page.viewAlbum(index);
            }

            listItemComponents: ListItemComponent {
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
                                title: qsTr("Add to Favorites")
                                imageSource: "asset:///images/ic_favorite.png"
                                onTriggered: {
                                    row.ListItem.view.favorite(row.ListItem.indexPath[0]);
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
                        }
                    ]
                }
            }

            onTriggered: {
                engine.request("play", {
                    "items": [ page.tracks[indexPath[0]] ],
                    "index": 0,
                    "radio": true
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
        ComponentDefinition {
            id: albumPage
            source: "AlbumPage.qml"
        }
    ]
}
