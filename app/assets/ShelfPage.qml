import bb.cascades 1.4
import bb.system 1.2
import bbmusic 1.0
import "offline.js" as Offline

// A page of shelves, as the engine's `browse` gives them: an artist (the picture and name, the
// top songs, then Albums, Singles & EPs, Videos, Featured on, Fans might also like) or a feed
// (Home: its shelves, and More while there are others; Home's Podcasts chip is the same feed
// with `params`). Each shelf under its header. A song plays with its radio; a podcast episode
// plays alone; an album or a playlist opens its page; an artist opens theirs. An artist's page
// has Play (the Signature action) for the top songs.
Page {
    id: page
    property variant navPane
    property string browseId: ""
    property string params: ""       // sent with browseId: Home's Podcasts chip is FEmusic_home and this
    property string podcastsParams: "ggNCSgQIDBADSgQICRABSgQIBxABSgQICBABSgQIBBABSgQIDhABSgQIAxABSgQIDRABSgQIChABSgQIBhABSgQIBRAB"
    property string browseReq: ""
    property string moreReq: ""
    property string saveReq: ""      // Download (save to Music) in flight
    property string continuation: ""
    property bool hasPlay: false
    property bool hasShare: false
    property bool isArtist: false
    property bool busy: false
    property bool failed: false
    property bool homeOffline: false   // Home failed to load: its links and a Retry row stand in
    property bool empty: false         // a feed that came back with no rows
    // The engine is still waking, not down: the spinner, not the error.
    property bool waking: failed && ! engine.connected && ! engine.down
    property variant tracks: []      // the top songs

    function art(url, size, none) {
        var f = url ? thumbs.file(url, size) : "";
        return f != "" ? f : none;
    }

    function load() {
        if (browseId == "" || browseReq != "") {
            return;
        }
        browseReq = engine.request("browse", {
            "id": browseId,
            "params": params
        });
        busy = browseReq != "";
        failed = ! busy;
        homeOffline = false;
    }

    function isHome() {
        return browseId == "FEmusic_home" && params == "";
    }

    // What were tabs of their own until the bar could not hold them (main.qml).
    function linkRows() {
        return [
            {
                "rowType": "link",
                "title": qsTr("Recently played"),
                "subtitle": qsTr("What you listened to, the latest first"),
                "image": "asset:///images/ic_recent.png",
                "target": "recent"
            },
            {
                "rowType": "link",
                "title": qsTr("Explore"),
                "subtitle": qsTr("New releases, trending, new videos"),
                "image": "asset:///images/ic_explore.png",
                "target": "FEmusic_explore"
            },
            {
                "rowType": "link",
                "title": qsTr("Podcasts"),
                "subtitle": qsTr("Episodes by genre"),
                "image": "asset:///images/ic_podcast.png",
                "target": "podcasts"
            }
        ];
    }

    // Home without the network: the links that work offline, and a way to try again.
    function fillOffline() {
        var rows = linkRows();
        rows.push({
            "rowType": "link",
            "title": qsTr("Retry"),
            "subtitle": qsTr("This page could not be loaded."),
            "image": "asset:///images/ic_recent.png",
            "target": "retry"
        });
        rowModel.clear();
        rowModel.append(rows);
        homeOffline = true;
        failed = false;
    }

    // The time of a song or an episode.
    function durText(item) {
        return item.duration_s > 0 ? player.fmt(item.duration_s * 1000) : "";
    }

    // Keeps one song on the phone (not a list): it plays with no network once it is whole.
    function download(item) {
        Offline.toggle(item, engine, player, notice, qsTr("Making it available offline."), qsTr("Removed from Offline."), qsTr("This song is offline with an album or playlist: remove that from Offline."));
    }

    // Copies one song into the phone's Music folder as a file.
    function save(item) {
        page.saveReq = engine.request("save", {
            "item": item
        });
    }

    function makeRow(item) {
        var episode = item.kind == "episode";
        var playable = item.kind == "song" || item.kind == "video" || episode;
        var sub = item.subtitle ? item.subtitle : "";
        if (episode && item.artist) {
            // The show, then YouTube's "148K views \u2022 Apr 16".
            sub = sub != "" ? item.artist + " \u2022 " + sub : item.artist;
        } else if (item.kind == "song") {
            // Under the artist's own name, the album and the plays say more than the name again.
            var parts = [];
            if (! isArtist && item.artist) {
                parts.push(item.artist);
            }
            if (item.album) {
                parts.push(item.album);
            }
            if (item.plays) {
                parts.push(item.plays);
            }
            if (parts.length > 0) {
                sub = parts.join(" • ");
            }
        }
        return {
            "rowType": episode && item.album_id ? "episode" : (playable ? "playable" : "other"),
            "id": item.id,
            "title": item.title,
            "subtitle": sub,
            "durationText": playable ? durText(item) : "",
            "offline": playable && player.isOffline(item.id),
            "thumbUrl": item.thumb ? item.thumb : "",
            "image": art(item.thumb, 120, "asset:///images/art_none.png"),
            "item": item
        };
    }

    // The rows of a result's shelves; "More" goes last when there is a continuation.
    function sectionRows(result) {
        var rows = [];
        var sections = result.sections ? result.sections : [];
        for (var s = 0; s < sections.length; s ++) {
            var items = sections[s].items ? sections[s].items : [];
            if (items.length == 0) {
                continue;
            }
            if (sections[s].title != "") {
                rows.push({
                    "rowType": "header",
                    "title": sections[s].title
                });
            }
            for (var k = 0; k < items.length; k ++) {
                rows.push(makeRow(items[k]));
            }
        }
        continuation = result.continuation ? result.continuation : "";
        if (continuation != "") {
            rows.push({
                "rowType": "more",
                "title": qsTr("More")
            });
        }
        return rows;
    }

    function fill(result) {
        // A local copy for the loop: reading the `tracks` property converts the whole list each time.
        var top = result.items ? result.items : [];
        tracks = top;
        isArtist = result.kind == "artist";
        var rows = [];
        if (isArtist) {
            rows.push({
                "rowType": "head",
                "title": result.title,
                "subtitle": result.subtitle ? result.subtitle : "",
                "thumbUrl": result.thumb ? result.thumb : "",
                "image": art(result.thumb, 226, "asset:///images/art_none_large.png")
            });
        }
        if (isHome()) {
            rows = rows.concat(linkRows());
        }
        if (top.length > 0) {
            rows.push({
                "rowType": "header",
                "title": qsTr("Top songs")
            });
            for (var i = 0; i < top.length; i ++) {
                rows.push(makeRow(top[i]));
            }
        }
        rows = rows.concat(sectionRows(result));
        rowModel.clear();
        if (rows.length > 0) {
            rowModel.append(rows);
        }
        homeOffline = false;
        empty = ! isHome() && rows.length == 0;
        // ActionItem has no `visible`: Play is on the bar only when there is something to play,
        // Share in the menu only for an artist (a feed has no link worth sending).
        if (top.length > 0 && ! hasPlay) {
            page.addAction(playAction, ActionBarPlacement.Signature);
            hasPlay = true;
        }
        if (isArtist && ! hasShare) {
            page.addAction(shareAction, ActionBarPlacement.InOverflow);
            hasShare = true;
        }
    }

    function more() {
        if (moreReq != "" || continuation == "") {
            return;
        }
        moreReq = engine.request("browse_more", {
            "continuation": continuation
        });
    }

    function open(item) {
        var p;
        if (item.kind == "album" || item.kind == "playlist" || item.kind == "show") {   // a show: AlbumPage too
            p = albumPage.createObject();
        } else if (item.kind == "artist") {
            p = artistPage.createObject();
        } else {
            notice.body = qsTr("Not yet");
            notice.show();
            return;
        }
        p.navPane = navPane;
        p.browseId = item.id;
        navPane.push(p);
    }

    function openLink(target) {
        if (target == "retry") {
            load();
            return;
        }
        var p = target == "recent" ? recentPage.createObject() : artistPage.createObject();
        p.navPane = navPane;
        if (target == "podcasts") {
            p.params = podcastsParams;      // before browseId: setting that loads the page
            p.browseId = "FEmusic_home";
        } else if (target != "recent") {
            p.browseId = target;
        }
        navPane.push(p);
    }

    // An episode's show: the page of its album_id, the same one an album has.
    function openShow(item) {
        var p = albumPage.createObject();
        p.navPane = navPane;
        p.browseId = item.album_id;
        navPane.push(p);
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
            } else if (page.isHome()) {
                page.fillOffline();
            }
        } else if (id == page.saveReq) {
            page.saveReq = "";
            if (ok) {
                notice.body = qsTr("Downloading %n song(s) to Music.", "", result.total);
                notice.show();
            }
        } else if (id == page.moreReq) {
            page.moreReq = "";
            if (ok) {
                // The "More" row sits last; the new rows replace it.
                var last = rowModel.size() - 1;
                if (last >= 0 && rowModel.value(last).rowType == "more") {
                    rowModel.removeAt(last);
                }
                var rows = page.sectionRows(result);
                if (rows.length > 0) {
                    rowModel.append(rows);
                }
            }
        }
    }

    function onOffline() {
        Offline.refresh(rowModel, player);
    }

    function onThumb(files, size) {
        for (var i = 0; i < rowModel.size(); i ++) {
            var row = rowModel.value(i);
            var file = row.thumbUrl ? files[row.thumbUrl] : undefined;
            if (file && row.image != file && size == (row.rowType == "head" ? 226 : 120)) {
                row.image = file;
                rowModel.replace(i, row);
            }
        }
    }

    // The country was changed in Settings: Home's shelves are of the old one. An answer still on
    // its way is of the old one too: forgetting its id drops it.
    function onEvent(name, fields) {
        if (name == "region" && browseId == "FEmusic_home") {
            browseReq = "";
            moreReq = "";
            load();
        }
    }

    // The engine is back (or was not there yet when the page was made): try again.
    function onLink() {
        if (engine.connected && (page.failed || page.homeOffline)) {
            page.load();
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
        engine.connectedChanged.connect(page.onLink);
        engine.event.connect(page.onEvent);
        thumbs.ready.connect(page.onThumb);
        player.offlineChanged.connect(page.onOffline);
        load();
    }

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
        Label {
            text: qsTr("Nothing here yet.")
            visible: page.empty && ! page.busy && ! page.failed
            horizontalAlignment: HorizontalAlignment.Center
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
                id: rowModel
            }

            function itemType(data, indexPath) {
                return data.rowType;
            }
            // Called by the rows' context actions (list items cannot see this page's ids).
            function queueAdd(indexPath, next) {
                engine.request("queue_add", {
                    "items": [ dataModel.data(indexPath).item ],
                    "next": next
                });
            }
            function favorite(indexPath) {
                engine.request("favorite", {
                    "item": dataModel.data(indexPath).item,
                    "on": true
                });
            }
            function download(indexPath) {
                page.download(dataModel.data(indexPath).item);
            }
            function save(indexPath) {
                page.save(dataModel.data(indexPath).item);
            }
            function viewShow(indexPath) {
                page.openShow(dataModel.data(indexPath).item);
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
                                text: ListItemData.subtitle
                                visible: ListItemData.subtitle != ""
                                textStyle.fontSize: FontSize.Small
                                textStyle.color: Color.create("#969696")
                                topMargin: ui.du(1)
                            }
                        }
                    }
                },
                ListItemComponent {
                    type: "header"
                    Header {
                        title: ListItemData.title
                    }
                },
                ListItemComponent {
                    type: "playable"
                    SongRow {
                        id: song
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
                                        song.ListItem.view.queueAdd(song.ListItem.indexPath, true);
                                    }
                                }
                                ActionItem {
                                    title: qsTr("Add to Queue")
                                    imageSource: "asset:///images/ic_add_queue.png"
                                    onTriggered: {
                                        song.ListItem.view.queueAdd(song.ListItem.indexPath, false);
                                    }
                                }
                                ActionItem {
                                    title: qsTr("Add to Favorites")
                                    imageSource: "asset:///images/ic_favorite.png"
                                    onTriggered: {
                                        song.ListItem.view.favorite(song.ListItem.indexPath);
                                    }
                                }
                                ActionItem {
                                    //: verb (keeps the song on the phone for offline play), the opposite of "Remove from Offline"
                                    title: ListItemData.offline ? qsTr("Remove from Offline") : qsTr("Make Available Offline")
                                    imageSource: ListItemData.offline ? "asset:///images/ic_clear.png" : "asset:///images/ic_offline.png"
                                    onTriggered: {
                                        song.ListItem.view.download(song.ListItem.indexPath);
                                    }
                                }
                                ActionItem {
                                    //: copies the songs into the phone's Music folder as files
                                    title: qsTr("Download")
                                    imageSource: "asset:///images/ic_download.png"
                                    onTriggered: {
                                        song.ListItem.view.save(song.ListItem.indexPath);
                                    }
                                }
                            }
                        ]
                    }
                },
                ListItemComponent {
                    type: "episode"
                    SongRow {
                        id: ep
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
                                    title: qsTr("Play Next")
                                    imageSource: "asset:///images/ic_play_next.png"
                                    onTriggered: {
                                        ep.ListItem.view.queueAdd(ep.ListItem.indexPath, true);
                                    }
                                }
                                ActionItem {
                                    title: qsTr("Add to Queue")
                                    imageSource: "asset:///images/ic_add_queue.png"
                                    onTriggered: {
                                        ep.ListItem.view.queueAdd(ep.ListItem.indexPath, false);
                                    }
                                }
                                ActionItem {
                                    title: qsTr("Add to Favorites")
                                    imageSource: "asset:///images/ic_favorite.png"
                                    onTriggered: {
                                        ep.ListItem.view.favorite(ep.ListItem.indexPath);
                                    }
                                }
                                ActionItem {
                                    //: verb (keeps the song on the phone for offline play), the opposite of "Remove from Offline"
                                    title: ListItemData.offline ? qsTr("Remove from Offline") : qsTr("Make Available Offline")
                                    imageSource: ListItemData.offline ? "asset:///images/ic_clear.png" : "asset:///images/ic_offline.png"
                                    onTriggered: {
                                        ep.ListItem.view.download(ep.ListItem.indexPath);
                                    }
                                }
                                ActionItem {
                                    //: copies the songs into the phone's Music folder as files
                                    title: qsTr("Download")
                                    imageSource: "asset:///images/ic_download.png"
                                    onTriggered: {
                                        ep.ListItem.view.save(ep.ListItem.indexPath);
                                    }
                                }
                                ActionItem {
                                    title: qsTr("View Podcast")
                                    imageSource: "asset:///images/ic_podcast.png"
                                    onTriggered: {
                                        ep.ListItem.view.viewShow(ep.ListItem.indexPath);
                                    }
                                }
                            }
                        ]
                    }
                },
                ListItemComponent {
                    type: "other"
                    StandardListItem {
                        title: ListItemData.title
                        description: ListItemData.subtitle
                        imageSource: ListItemData.image
                    }
                },
                ListItemComponent {
                    type: "more"
                    StandardListItem {
                        title: ListItemData.title
                    }
                },
                ListItemComponent {
                    type: "link"
                    StandardListItem {
                        title: ListItemData.title
                        description: ListItemData.subtitle
                        imageSource: ListItemData.image
                    }
                }
            ]

            onTriggered: {
                var entry = dataModel.data(indexPath);
                if (entry.rowType == "playable" || entry.rowType == "episode") {
                    engine.request("play", {
                        "items": [ entry.item ],
                        "index": 0,
                        "radio": entry.item.kind != "episode"      // an episode has no radio worth having
                    });
                } else if (entry.rowType == "other") {
                    page.open(entry.item);
                } else if (entry.rowType == "more") {
                    page.more();
                } else if (entry.rowType == "link") {
                    page.openLink(entry.target);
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
        ComponentDefinition {
            id: albumPage
            source: "AlbumPage.qml"
        },
        ComponentDefinition {
            id: artistPage
            source: "ShelfPage.qml"
        },
        ComponentDefinition {
            id: recentPage
            source: "RecentPage.qml"
        },
        InvokeActionItem {
            id: shareAction
            query {
                mimeType: "text/plain"
                invokeActionId: "bb.action.SHARE"
            }
            onTriggered: {
                data = "https://music.youtube.com/channel/" + page.browseId;
            }
        },
        ActionItem {
            id: playAction
            //: verb, starts playback
            title: qsTr("Play")
            imageSource: "asset:///images/ic_play.png"
            onTriggered: {
                engine.request("play", {
                    "items": page.tracks,
                    "index": 0,
                    "radio": false
                });
            }
        }
    ]
}
