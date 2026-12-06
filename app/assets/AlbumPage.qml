import bb.cascades 1.4
import bb.system 1.2
import bbmusic 1.0
import "offline.js" as Offline

// An album's page (or a playlist's: the engine's `browse` answers both alike; or a podcast show's,
// whose rows are episodes). The cover with the title, artist, year and length scrolls away with
// the list; under it the tracks. A tap plays the album from that track; Play (the Signature
// action) from the first; Shuffle in a random order. On a show a tap plays that episode alone.
Page {
    id: page
    property variant navPane
    property string browseId: ""
    property string browseReq: ""
    property bool busy: false
    property bool failed: false
    // The engine is still waking, not down: the spinner, not the error.
    property bool waking: failed && ! engine.connected && ! engine.down
    property bool isAlbum: true
    property bool isShow: false
    property string showName: ""
    property variant info            // the page's artist_id and playlist_id
    property variant tracks: []      // its items
    property string albumArtist: ""
    property string moreReq: ""
    property int pages: 0
    // The download of this album or playlist (not of a show), as the engine's `download` answers:
    // `dlId` is the engine's own spelling of the id, the one its events carry.
    property string dlId: ""
    property bool dlOn: false
    property int dlTotal: 0
    property int dlOffline: 0
    property bool dlPaused: false
    property bool dlAsked: false     // the question was answered: the action can be used
    property bool dlBusy: false      // a download request is in flight
    property string dlReq: ""
    property string dlAction: ""     // what dlReq is: ask, add, remove or refresh
    property string saveReq: ""      // a row's Download (save to Music) in flight
    property string listSaveReq: ""  // the whole list's Download or Stop Download in flight
    property string savesReq: ""     // the question of which saves are running, in flight
    property bool saving: false      // this list is being saved to Music: the action then stops it
    property string savedReq: ""     // the question of how many of its files are in Music, in flight
    property int savedCount: -1      // how many of the list's files are in Music (-1: not known yet)
    property int saveTotal: 0        // of how many
    property string checkReq: ""     // the fresh `saved` a tap on Download asks before it decides, in flight
    property bool hasDl: false       // the actions were added to the page
    property bool hasRefresh: false

    function art(url, size, none) {
        var f = url ? thumbs.file(url, size) : "";
        return f != "" ? f : none;
    }

    function load() {
        if (browseId == "" || browseReq != "") {
            return;
        }
        browseReq = engine.request("browse", {
            "id": browseId
        });
        busy = browseReq != "";
        failed = ! busy;
    }

    // The rows of `items`, the first of which is track number `first` + 1.
    function trackRows(items, first) {
        var rows = [];
        for (var i = 0; i < items.length; i ++) {
            var t = items[i];
            var sub;
            if (isShow) {
                sub = t.subtitle ? t.subtitle : "";     // YouTube's "148K views \u2022 Apr 16"
            } else if (isAlbum) {
                // The album's artist is in the header: a row names its own only when it differs.
                sub = t.artist && t.artist != albumArtist ? t.artist : "";
                if (t.plays) {
                    sub = sub != "" ? sub + " \u2022 " + t.plays : t.plays;
                }
            } else {
                sub = t.artist ? t.artist : "";
                if (t.album) {
                    sub = sub != "" ? sub + " \u2022 " + t.album : t.album;
                }
            }
            rows.push({
                "id": t.id,
                "rowType": isAlbum ? "track" : (isShow ? "etrack" : "ptrack"),
                "title": isAlbum ? (first + i + 1) + ".  " + t.title : t.title,
                "subtitle": sub,
                "durationText": t.duration_s > 0 ? player.fmt(t.duration_s * 1000) : "",
                "offline": player.isOffline(t.id),
                "thumbUrl": ! isAlbum && t.thumb ? t.thumb : "",
                "image": isAlbum ? "" : art(t.thumb, 120, "asset:///images/art_none.png")
            });
        }
        return rows;
    }

    // A long playlist comes a page at a time: the next one is asked for as soon as one is in,
    // so that Play has the whole list. ponytail: at most 20 pages (about 2000 tracks).
    function more(continuation) {
        if (continuation && pages < 20) {
            pages ++;
            moreReq = engine.request("browse_more", {
                "continuation": continuation
            });
        }
    }

    // The line under the header: empty when this is not a download.
    function dlText() {
        if (! dlOn) {
            return "";
        }
        if (dlOffline >= dlTotal) {
            return qsTr("Available offline");
        }
        if (dlPaused) {
            return qsTr("Paused: %1 of %2").arg(dlOffline).arg(dlTotal);
        }
        return qsTr("Offline: %1 of %2").arg(dlOffline).arg(dlTotal);
    }

    function dlHead() {
        if (trackModel.size() > 0) {
            var row = trackModel.value(0);
            row.download = dlText();
            trackModel.replace(0, row);
        }
    }

    function dlSend(action, args) {
        if (dlReq != "") {
            return;
        }
        dlAction = action;
        dlReq = engine.request("download", args);
        dlBusy = dlReq != "";
    }

    function askDownload() {
        dlSend("ask", {
            "id": browseId
        });
    }

    // The bar's action: Make Available Offline; Stop Download or Remove from Offline, which the engine
    // takes alike (a download stopped is removed).
    function toggleDownload() {
        removeDownload(! dlOn);
    }

    function removeDownload(on) {
        dlSend(on ? "add" : "remove", {
            "id": dlId,
            "on": on
        });
    }

    // Reading the list again: new tracks are queued, the ones gone from it are let go.
    function refreshDownload() {
        dlSend("refresh", {
            "id": dlId,
            "on": true
        });
    }

    function dlCounts(r) {
        dlOn = r.on;
        dlTotal = r.total;
        dlOffline = r.offline;
        dlPaused = r.paused ? true : false;
        dlHead();
    }

    // The engine's id of this list, the one its save events carry.
    function saveId() {
        return dlId != "" ? dlId : browseId;
    }

    // Is this list being saved already (the page was closed and opened again), and how many of its files
    // are in Music? The last `saved` asked is the one that counts.
    function askSaves() {
        if (savesReq == "") {
            savesReq = engine.request("saves", {});
        }
        savedReq = engine.request("saved", {
            "id": saveId()
        });
    }

    // A tap on Download, with the fresh count of what is in Music: none, start; some, ask; all, say so.
    function decideSave(saved, total) {
        if (total > 0 && saved >= total) {
            notice.body = qsTr("All %n song(s) are already in Music.", "", total);
            notice.show();
        } else if (saved > 0) {
            saveDialog.title = qsTr("Already in Music");
            saveDialog.body = qsTr("%1 of %2 songs are already in Music. Download the other %3?").arg(saved).arg(total).arg(total - saved);
            saveDialog.show();
        } else {
            startSave();
        }
    }

    function startSave() {
        listSaveReq = engine.request("save", {
            "id": saveId()
        });
    }

    function dlReplied(result) {
        dlId = result.id;
        dlAsked = true;
        dlCounts(result);
        if (dlAction == "ask") {
            askSaves();
        }
        if (dlAction == "add") {
            notice.body = qsTr("Making %n song(s) available offline.", "", result.total);
            notice.show();
        } else if (dlAction == "remove") {
            notice.body = qsTr("Removed from Offline.");
            notice.show();
        } else if (dlAction == "refresh") {
            notice.body = qsTr("Offline list refreshed.");
            notice.show();
        }
    }

    function fill(result) {
        // A local copy: reading the `tracks` property converts the whole list each time.
        var items = result.items ? result.items : [];
        isAlbum = result.kind == "album";
        isShow = result.kind == "show";
        showName = result.title ? result.title : "";
        albumArtist = result.artist ? result.artist : "";
        tracks = items;
        // The header's facts only: the tracks are in `tracks`.
        info = {
            "artist_id": result.artist_id ? result.artist_id : "",
            "playlist_id": result.playlist_id ? result.playlist_id : ""
        };
        var rows = [ {
                "rowType": "head",
                "title": result.title,
                "artist": albumArtist,
                "subtitle": result.subtitle ? result.subtitle : "",
                "second": result.second_subtitle ? result.second_subtitle : "",
                "download": dlText(),
                "thumbUrl": result.thumb ? result.thumb : "",
                "image": art(result.thumb, 226, "asset:///images/art_none_large.png")
            } ];
        rows = rows.concat(trackRows(items, 0));
        trackModel.clear();
        trackModel.append(rows);
        pages = 0;
        more(result.continuation);
        // ActionItem has no `visible`: Download is added to the page for an album or a playlist
        // only, Refresh for a playlist only (an album does not change).
        if (! isShow) {
            if (! hasDl) {
                page.addAction(downloadAction, ActionBarPlacement.InOverflow);
                page.addAction(saveAction, ActionBarPlacement.InOverflow);
                hasDl = true;
            }
            if (! isAlbum && ! hasRefresh) {
                page.addAction(refreshAction, ActionBarPlacement.InOverflow);
                hasRefresh = true;
            }
            if (! dlAsked) {
                askDownload();
            }
        }
    }

    function fillMore(result) {
        var items = result.items ? result.items : [];
        if (items.length == 0) {
            return;
        }
        if (isShow) {
            // The next episodes name no show (the engine named the first page's): it is this page's.
            for (var k = 0; k < items.length; k ++) {
                items[k].artist = showName;
                items[k].album_id = browseId;
            }
        }
        var all = tracks;
        trackModel.append(trackRows(items, all.length));
        tracks = all.concat(items);
        more(result.continuation);
    }

    function play(index) {
        if (tracks.length > 0) {
            engine.request("play", {
                "items": tracks,
                "index": index,
                "radio": false
            });
        }
    }

    // A show's episode on its own: no list to run on into, no radio.
    function playOne(index) {
        engine.request("play", {
            "items": [ tracks[index] ],
            "index": 0,
            "radio": false
        });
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

    // Keeps one song on the phone, apart from this page's own download.
    function downloadSong(index) {
        Offline.toggle(tracks[index], engine, player, notice, qsTr("Making it available offline."), qsTr("Removed from Offline."), qsTr("This song is offline with an album or playlist: remove that from Offline."));
    }

    function viewArtist() {
        if (! info || ! info.artist_id) {
            notice.body = qsTr("This artist has no page.");
            notice.show();
            return;
        }
        var p = shelfPage.createObject();
        p.navPane = navPane;
        p.browseId = info.artist_id;
        navPane.push(p);
    }

    function queueAdd(items, next) {
        if (items.length > 0) {
            engine.request("queue_add", {
                "items": items,
                "next": next
            });
            notice.body = next ? qsTr("Plays next.") : qsTr("Added to the queue.");
            notice.show();
        }
    }

    function onReply(id, ok, result, code, message) {
        if (id == "") {
            return;
        }
        if (id == page.browseReq) {
            page.browseReq = "";
            page.busy = false;
            page.failed = ! ok;      // main.qml shows why
            if (ok) {
                page.fill(result);
            }
        } else if (id == page.moreReq) {
            page.moreReq = "";
            if (ok) {
                page.fillMore(result);
            }
        } else if (id == page.dlReq) {
            page.dlReq = "";
            page.dlBusy = false;      // main.qml shows why a request failed
            if (ok) {
                page.dlReplied(result);
            }
        } else if (id == page.saveReq) {
            page.saveReq = "";
            if (ok) {
                notice.body = qsTr("Downloading %n song(s) to Music.", "", result.total);
                notice.show();
            }
        } else if (id == page.listSaveReq) {
            page.listSaveReq = "";
            if (ok && result.total !== undefined) {      // the start's answer; a stop's has `stopped`
                page.saving = true;
                notice.body = qsTr("Downloading %n song(s) to Music.", "", result.total);
                notice.show();
            }
        } else if (id == page.savedReq) {
            page.savedReq = "";
            if (ok) {
                page.savedCount = result.saved;
                page.saveTotal = result.total;
            }
        } else if (id == page.checkReq) {
            page.checkReq = "";
            if (ok) {
                page.savedCount = result.saved;
                page.saveTotal = result.total;
                page.decideSave(result.saved, result.total);
            }
        } else if (id == page.savesReq) {
            page.savesReq = "";
            if (ok) {
                var mine = page.saveId();
                var found = false;
                for (var i = 0; i < result.items.length; i ++) {
                    if (result.items[i].id == mine) {
                        found = true;
                    }
                }
                page.saving = found;
            }
        }
    }

    // Every change of this page's download, and each of its tracks that completes.
    function onEvent(name, fields) {
        if (name == "download" && page.dlId != "" && fields.id == page.dlId) {
            page.dlCounts(fields);
        } else if (name == "save" && page.dlAsked && fields.id == page.saveId()) {
            page.saving = fields.done + fields.failed < fields.total;
            if (! page.saving) {      // over, or stopped: some files are in Music now
                page.savedReq = engine.request("saved", {
                    "id": page.saveId()
                });
            }
        }
    }

    function onOffline() {
        Offline.refresh(trackModel, player);
    }

    function onThumb(files, size) {
        for (var i = 0; i < trackModel.size(); i ++) {
            var row = trackModel.value(i);
            var file = row.thumbUrl ? files[row.thumbUrl] : undefined;
            if (file && row.image != file && size == (row.rowType == "head" ? 226 : 120)) {
                row.image = file;
                trackModel.replace(i, row);
            }
        }
    }

    // The engine is back (or was not there yet when the page was made): try again.
    function onLink() {
        if (engine.connected && page.failed) {
            page.load();
        } else if (engine.connected && page.hasDl && ! page.dlAsked) {
            page.askDownload();
        } else if (engine.connected && page.dlAsked) {
            page.askSaves();
        }
    }

    // Called by main.qml when the page has been popped.
    // One try each: a disconnect that throws must not leave the others connected.
    function cleanup() {
        try {
            engine.reply.disconnect(page.onReply);
        } catch (e0) {
        }
        try {
            engine.connectedChanged.disconnect(page.onLink);
        } catch (e9) {
        }
        try {
            engine.event.disconnect(page.onEvent);
        } catch (e8) {
        }
        try {
            thumbs.ready.disconnect(page.onThumb);
        } catch (e1) {
        }
        try {
            player.offlineChanged.disconnect(page.onOffline);
        } catch (e7) {
        }
    }

    onBrowseIdChanged: {
        load();
    }

    onCreationCompleted: {
        engine.reply.connect(page.onReply);
        engine.event.connect(page.onEvent);
        engine.connectedChanged.connect(page.onLink);
        thumbs.ready.connect(page.onThumb);
        player.offlineChanged.connect(page.onOffline);
        load();
    }

    // Letter shortcuts are safe here: no text field on this page.
    actions: [
        ActionItem {
            //: verb, plays the list in random order
            title: qsTr("Shuffle")
            imageSource: "asset:///images/ic_shuffle.png"
            ActionBar.placement: ActionBarPlacement.OnBar
            shortcuts: Shortcut {
                key: "S"
            }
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
            //: verb, starts playback
            title: qsTr("Play")
            imageSource: "asset:///images/ic_play.png"
            ActionBar.placement: ActionBarPlacement.Signature
            onTriggered: {
                page.play(0);
            }
        },
        ActionItem {
            //: puts the song right after the one playing
            title: qsTr("Play Next")
            imageSource: "asset:///images/ic_play_next.png"
            ActionBar.placement: ActionBarPlacement.InOverflow
            onTriggered: {
                page.queueAdd(page.tracks, true);
            }
        },
        ActionItem {
            title: qsTr("Add to Queue")
            imageSource: "asset:///images/ic_add_queue.png"
            ActionBar.placement: ActionBarPlacement.InOverflow
            onTriggered: {
                page.queueAdd(page.tracks, false);
            }
        },
        ActionItem {
            title: qsTr("View Artist")
            imageSource: "asset:///images/ic_artist.png"
            ActionBar.placement: ActionBarPlacement.InOverflow
            onTriggered: {
                page.viewArtist();
            }
        },
        InvokeActionItem {
            ActionBar.placement: ActionBarPlacement.InOverflow
            query {
                mimeType: "text/plain"
                invokeActionId: "bb.action.SHARE"
            }
            onTriggered: {
                data = page.info && page.info.playlist_id ? "https://music.youtube.com/playlist?list=" + page.info.playlist_id : "https://music.youtube.com/browse/" + page.browseId;
            }
        }
    ]

    Container {
        layout: StackLayout {
        }

        ConnectionBar {
        }
        // While the page loads: the spinner in the middle of what the list will fill (the
        // user, 2026-11-14: it sat at the top).
        Container {
            visible: page.busy || page.waking
            horizontalAlignment: HorizontalAlignment.Fill
            layout: DockLayout {
            }
            layoutProperties: StackLayoutProperties {
                spaceQuota: 1
            }
            ActivityIndicator {
                running: page.busy || page.waking
                horizontalAlignment: HorizontalAlignment.Center
                verticalAlignment: VerticalAlignment.Center
                preferredWidth: ui.du(12)
                preferredHeight: ui.du(12)
            }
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
                    page.load();
                }
            }
        }

        ListView {
            id: list
            visible: ! page.busy && ! page.failed
            layoutProperties: StackLayoutProperties {
                spaceQuota: 1
            }
            dataModel: ArrayDataModel {
                id: trackModel
            }

            function itemType(data, indexPath) {
                return data.rowType;
            }
            // Called by the rows' context actions (list items cannot see this page's ids). Row 0
            // is the header: track n is row n + 1.
            function queueAdd(indexPath, next) {
                page.queueAdd([ page.tracks[indexPath[0] - 1] ], next);
            }
            function favorite(indexPath) {
                engine.request("favorite", {
                    "item": page.tracks[indexPath[0] - 1],
                    "on": true
                });
            }
            function download(indexPath) {
                page.downloadSong(indexPath[0] - 1);
            }
            function save(indexPath) {
                page.saveReq = engine.request("save", {
                    "item": page.tracks[indexPath[0] - 1]
                });
            }
            function radio(indexPath) {
                engine.request("play", {
                    "items": [ page.tracks[indexPath[0] - 1] ],
                    "index": 0,
                    "radio": true
                });
            }

            listItemComponents: [
                ListItemComponent {
                    type: "head"
                    Container {
                        layout: StackLayout {
                            orientation: LayoutOrientation.LeftToRight
                        }
                        leftPadding: ui.du(2)
                        rightPadding: ui.du(2)
                        topPadding: ui.du(2)
                        bottomPadding: ui.du(2)
                        ImageView {
                            imageSource: ListItemData.image
                            preferredWidth: ui.du(24)
                            preferredHeight: ui.du(24)
                            minWidth: ui.du(24)
                            scalingMethod: ScalingMethod.AspectFill
                            loadEffect: ImageViewLoadEffect.None
                            verticalAlignment: VerticalAlignment.Center
                        }
                        Container {
                            leftMargin: ui.du(2)
                            verticalAlignment: VerticalAlignment.Center
                            layoutProperties: StackLayoutProperties {
                                spaceQuota: 1
                            }
                            Label {
                                text: ListItemData.title
                                multiline: true
                                autoSize.maxLineCount: 3
                                textStyle.fontSize: FontSize.Large
                                textStyle.color: Color.White
                                bottomMargin: 0
                            }
                            Label {
                                text: ListItemData.artist
                                visible: ListItemData.artist != ""
                                textStyle.fontSize: FontSize.Medium
                                textStyle.color: Color.White
                                topMargin: 0
                                bottomMargin: 0
                            }
                            Label {
                                text: ListItemData.subtitle
                                visible: ListItemData.subtitle != ""
                                textStyle.fontSize: FontSize.Small
                                textStyle.color: Color.create("#969696")
                                topMargin: ui.du(1)
                                bottomMargin: 0
                            }
                            Label {
                                text: ListItemData.second
                                visible: ListItemData.second != ""
                                textStyle.fontSize: FontSize.Small
                                textStyle.color: Color.create("#969696")
                                topMargin: 0
                            }
                            Label {
                                text: ListItemData.download
                                visible: ListItemData.download != ""
                                textStyle.fontSize: FontSize.Small
                                textStyle.color: Color.White
                                topMargin: 0
                            }
                        }
                    }
                },
                ListItemComponent {
                    type: "track"
                    SongRow {
                        id: track
                        title: ListItemData.title
                        description: ListItemData.subtitle
                        status: ListItemData.durationText
                        offline: ListItemData.offline ? true : false
                        imageShown: false
                        contextActions: [
                            ActionSet {
                                title: ListItemData.title
                                ActionItem {
                                    title: qsTr("Play Next")
                                    imageSource: "asset:///images/ic_play_next.png"
                                    onTriggered: {
                                        track.ListItem.view.queueAdd(track.ListItem.indexPath, true);
                                    }
                                }
                                ActionItem {
                                    title: qsTr("Add to Queue")
                                    imageSource: "asset:///images/ic_add_queue.png"
                                    onTriggered: {
                                        track.ListItem.view.queueAdd(track.ListItem.indexPath, false);
                                    }
                                }
                                ActionItem {
                                    title: qsTr("Add to Favorites")
                                    imageSource: "asset:///images/ic_favorite.png"
                                    onTriggered: {
                                        track.ListItem.view.favorite(track.ListItem.indexPath);
                                    }
                                }
                                ActionItem {
                                    //: verb (keeps the song on the phone for offline play), the opposite of "Remove from Offline"
                                    title: ListItemData.offline ? qsTr("Remove from Offline") : qsTr("Make Available Offline")
                                    imageSource: ListItemData.offline ? "asset:///images/ic_clear.png" : "asset:///images/ic_offline.png"
                                    onTriggered: {
                                        track.ListItem.view.download(track.ListItem.indexPath);
                                    }
                                }
                                ActionItem {
                                    //: copies the songs into the phone's Music folder as files
                                    title: qsTr("Download")
                                    imageSource: "asset:///images/ic_download.png"
                                    onTriggered: {
                                        track.ListItem.view.save(track.ListItem.indexPath);
                                    }
                                }
                                ActionItem {
                                    title: qsTr("Start Radio")
                                    imageSource: "asset:///images/ic_radio.png"
                                    onTriggered: {
                                        track.ListItem.view.radio(track.ListItem.indexPath);
                                    }
                                }
                            }
                        ]
                    }
                },
                ListItemComponent {
                    type: "etrack"
                    SongRow {
                        id: etrack
                        title: ListItemData.title
                        description: ListItemData.subtitle
                        status: ListItemData.durationText
                        offline: ListItemData.offline ? true : false
                        imageSource: ListItemData.image
                        contextActions: [
                            ActionSet {
                                title: ListItemData.title
                                ActionItem {
                                    title: qsTr("Play Next")
                                    imageSource: "asset:///images/ic_play_next.png"
                                    onTriggered: {
                                        etrack.ListItem.view.queueAdd(etrack.ListItem.indexPath, true);
                                    }
                                }
                                ActionItem {
                                    title: qsTr("Add to Queue")
                                    imageSource: "asset:///images/ic_add_queue.png"
                                    onTriggered: {
                                        etrack.ListItem.view.queueAdd(etrack.ListItem.indexPath, false);
                                    }
                                }
                                ActionItem {
                                    title: qsTr("Add to Favorites")
                                    imageSource: "asset:///images/ic_favorite.png"
                                    onTriggered: {
                                        etrack.ListItem.view.favorite(etrack.ListItem.indexPath);
                                    }
                                }
                                ActionItem {
                                    //: verb (keeps the song on the phone for offline play), the opposite of "Remove from Offline"
                                    title: ListItemData.offline ? qsTr("Remove from Offline") : qsTr("Make Available Offline")
                                    imageSource: ListItemData.offline ? "asset:///images/ic_clear.png" : "asset:///images/ic_offline.png"
                                    onTriggered: {
                                        etrack.ListItem.view.download(etrack.ListItem.indexPath);
                                    }
                                }
                                ActionItem {
                                    //: copies the songs into the phone's Music folder as files
                                    title: qsTr("Download")
                                    imageSource: "asset:///images/ic_download.png"
                                    onTriggered: {
                                        etrack.ListItem.view.save(etrack.ListItem.indexPath);
                                    }
                                }
                            }
                        ]
                    }
                },
                ListItemComponent {
                    type: "ptrack"
                    SongRow {
                        id: ptrack
                        title: ListItemData.title
                        description: ListItemData.subtitle
                        status: ListItemData.durationText
                        offline: ListItemData.offline ? true : false
                        imageSource: ListItemData.image
                        contextActions: [
                            ActionSet {
                                title: ListItemData.title
                                ActionItem {
                                    title: qsTr("Play Next")
                                    imageSource: "asset:///images/ic_play_next.png"
                                    onTriggered: {
                                        ptrack.ListItem.view.queueAdd(ptrack.ListItem.indexPath, true);
                                    }
                                }
                                ActionItem {
                                    title: qsTr("Add to Queue")
                                    imageSource: "asset:///images/ic_add_queue.png"
                                    onTriggered: {
                                        ptrack.ListItem.view.queueAdd(ptrack.ListItem.indexPath, false);
                                    }
                                }
                                ActionItem {
                                    title: qsTr("Add to Favorites")
                                    imageSource: "asset:///images/ic_favorite.png"
                                    onTriggered: {
                                        ptrack.ListItem.view.favorite(ptrack.ListItem.indexPath);
                                    }
                                }
                                ActionItem {
                                    //: verb (keeps the song on the phone for offline play), the opposite of "Remove from Offline"
                                    title: ListItemData.offline ? qsTr("Remove from Offline") : qsTr("Make Available Offline")
                                    imageSource: ListItemData.offline ? "asset:///images/ic_clear.png" : "asset:///images/ic_offline.png"
                                    onTriggered: {
                                        ptrack.ListItem.view.download(ptrack.ListItem.indexPath);
                                    }
                                }
                                ActionItem {
                                    //: copies the songs into the phone's Music folder as files
                                    title: qsTr("Download")
                                    imageSource: "asset:///images/ic_download.png"
                                    onTriggered: {
                                        ptrack.ListItem.view.save(ptrack.ListItem.indexPath);
                                    }
                                }
                                ActionItem {
                                    title: qsTr("Start Radio")
                                    imageSource: "asset:///images/ic_radio.png"
                                    onTriggered: {
                                        ptrack.ListItem.view.radio(ptrack.ListItem.indexPath);
                                    }
                                }
                            }
                        ]
                    }
                }
            ]

            onTriggered: {
                if (indexPath[0] > 0) {
                    if (page.isShow) {
                        page.playOne(indexPath[0] - 1);
                    } else {
                        page.play(indexPath[0] - 1);
                    }
                }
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
            confirmButton.label: qsTr("Download")
            cancelButton.label: qsTr("Cancel")
            onFinished: {
                if (value == SystemUiResult.ConfirmButtonSelection) {
                    page.startSave();
                }
            }
        },
        ComponentDefinition {
            id: shelfPage
            source: "ShelfPage.qml"
        },
        ActionItem {
            id: downloadAction
            property string step: ! page.dlOn ? "add" : page.dlOffline >= page.dlTotal ? "remove" : "stop"
            //: the album's or playlist's offline button: Make Available Offline (keeps it on the phone), Stop Download (while songs are missing; it removes the offline copy), Remove from Offline
            title: step == "add" ? qsTr("Make Available Offline") : step == "stop" ? qsTr("Stop Download") : qsTr("Remove from Offline")
            imageSource: step == "stop" ? "asset:///images/ic_stop.png" : step == "remove" ? "asset:///images/ic_clear.png" : "asset:///images/ic_offline.png"
            enabled: page.dlAsked && ! page.dlBusy
            onTriggered: {
                page.toggleDownload();
            }
        },
        ActionItem {
            id: saveAction
            property bool all: page.savedCount >= 0 && page.saveTotal > 0 && page.savedCount >= page.saveTotal   // every file is in Music
            //: copies the songs into the phone's Music folder as files: Download, Stop Download (stops that copy), Downloaded (every song is there)
            title: page.saving ? qsTr("Stop Download") : all ? qsTr("Downloaded") : qsTr("Download")
            imageSource: "asset:///images/ic_download.png"
            enabled: page.dlAsked && page.listSaveReq == "" && page.checkReq == ""
            onTriggered: {
                if (page.saving) {
                    page.listSaveReq = engine.request("save", {
                        "id": page.saveId(),
                        "stop": true
                    });
                } else {
                    page.checkReq = engine.request("saved", {
                        "id": page.saveId()
                    });
                }
            }
        },
        ActionItem {
            id: refreshAction
            //: reads the playlist's songs again
            title: qsTr("Refresh Offline")
            imageSource: "asset:///images/ic_offline.png"
            enabled: page.dlOn && ! page.dlBusy
            onTriggered: {
                page.refreshDownload();
            }
        }
    ]
}
