import bb.cascades 1.4
import bb.system 1.2
import bbmusic 1.0

// The downloads: albums, playlists and single songs kept on the phone (the engine's `downloads`),
// the latest added first, readable without the network. Pushed from the Library page. A tap on an
// album or a playlist opens its songs (FavoritesPage with a download id), on a song plays it; a
// row's menu removes it. The engine downloads the songs by itself; its `download` events keep the
// counts here up to date.
Page {
    id: page
    property variant navPane
    property variant downloads: []
    property string listReq: ""
    property string saveReq: ""         // Download (save to Music) in flight
    property string checkReq: ""        // the fresh `saved` a tap on Copy into Music asks before it decides, in flight
    property string checkId: ""         // the download that tap was on, copied if the user confirms
    property string songReq: ""         // a song download's item being read, to play it
    property string savesReq: ""        // the question of which copies into Music are running, in flight
    property variant copies: []         // the copies running: {id, title, done, failed, total}
    property bool asked: false
    property bool failed: false
    property bool incomplete: false     // some download still has songs to fetch
    // The engine is still waking, not down: the spinner, not the error.
    property bool waking: failed && ! engine.connected && ! engine.down

    function art(url) {
        var f = url ? thumbs.file(url, 120) : "";
        return f != "" ? f : "asset:///images/art_none.png";
    }

    function refresh() {
        if (listReq == "") {
            listReq = engine.request("downloads", {});
            failed = listReq == "";
        }
    }

    function isCopying(id) {
        var cs = copies;
        for (var i = 0; i < cs.length; i ++) {
            if (cs[i].id == id) {
                return true;
            }
        }
        return false;
    }

    // The line over the list: the first copy, and how many others run.
    function copyText(cs) {
        if (cs.length == 0) {
            return "";
        }
        //: the copy in progress, under the line "Copying into Music": its title, then songs done of all
        var t = qsTr("%1, %2 of %3").arg(cs[0].title).arg(cs[0].done + cs[0].failed).arg(cs[0].total);
        if (cs.length > 1) {
            t += qsTr(" (and %n more)", "", cs.length - 1);
        }
        return t;
    }

    function stopCopies() {
        var cs = copies;
        for (var i = 0; i < cs.length; i ++) {
            engine.request("save", {
                "id": cs[i].id,
                "stop": true
            });
        }
    }

    // The rows of the downloads being copied say Stop Copy; changed in place.
    function markCopying() {
        var items = downloads;
        for (var i = 0; i < items.length && i < rowModel.size(); i ++) {
            var on = isCopying(items[i].id);
            var row = rowModel.value(i);
            if ((row.copying ? true : false) != on) {
                row.copying = on;
                rowModel.replace(i, row);
            }
        }
    }

    function askCopies() {
        if (savesReq == "") {
            savesReq = engine.request("saves", {});
        }
    }

    // A `save` event: the entry's count, or its end (done + failed reaches the total, stopped or not).
    function onSave(f) {
        var cs = copies;
        var at = -1;
        for (var i = 0; i < cs.length; i ++) {
            if (cs[i].id == f.id) {
                at = i;
                break;
            }
        }
        var over = f.done + f.failed >= f.total;
        if (at >= 0 && over) {
            cs.splice(at, 1);
        } else if (at >= 0) {
            cs[at].done = f.done;
            cs[at].failed = f.failed;
            cs[at].total = f.total;
        } else if (! over) {
            cs.push({
                "id": f.id,
                "title": f.title ? f.title : "",
                "done": f.done,
                "failed": f.failed,
                "total": f.total
            });
        } else {
            return;
        }
        copies = cs;
        markCopying();
    }

    function isSong(d) {
        return d.kind == "song" || d.kind == "video" || d.kind == "episode";
    }

    // "12/14" while songs are missing, nothing once the download is whole (a whole song
    // download shows the offline icon, as its row has elsewhere: "offline" in the row).
    function statusOf(d) {
        if (d.paused && d.offline < d.total) {
            return qsTr("Paused");
        }
        if (d.offline < d.total) {
            return d.offline + "/" + d.total;
        }
        return "";
    }

    function recount() {
        var items = downloads;      // a local copy for the loop
        var any = false;
        for (var i = 0; i < items.length; i ++) {
            if (items[i].offline < items[i].total && ! items[i].paused) {
                any = true;
            }
        }
        incomplete = any;
    }

    function fill(result) {
        // A local copy for the loop: reading the `downloads` property converts the whole list each time.
        var items = result.items ? result.items : [];
        downloads = items;
        var rows = [];
        for (var i = 0; i < items.length; i ++) {
            var d = items[i];
            rows.push({
                "title": d.title,
                "subtitle": d.subtitle ? d.subtitle : "",
                "status": statusOf(d),
                "thumbUrl": d.thumb ? d.thumb : "",
                "image": art(d.thumb),
                "done": d.offline,      // songs offline so far (the bar)
                "offline": d.offline >= d.total && isSong(d),
                "total": d.total,
                "paused": d.paused ? true : false,
                "copying": false,       // markCopying() below
                "rowType": d.offline < d.total ? "busy" : "whole"
            });
        }
        rowModel.clear();
        if (rows.length > 0) {
            rowModel.append(rows);
        }
        asked = true;
        recount();
        markCopying();
    }

    function open(index) {
        var d = downloads[index];
        if (isSong(d)) {
            // The one item is in the store: read it, and play it alone (no radio: it must work offline).
            if (songReq == "") {
                songReq = engine.request("download_tracks", {
                    "id": d.id
                });
            }
            return;
        }
        var p = tracksPage.createObject();
        p.navPane = navPane;
        p.downloadKind = d.kind;
        p.downloadTitle = d.title;
        p.downloadId = d.id;        // last: it is what sets the page's actions up
        p.refresh();
        navPane.push(p);
    }

    function removeDownload(index) {
        engine.request("download", {
            "id": downloads[index].id,
            "on": false
        });
    }

    // The `download` event that follows updates the row.
    function pauseDownload(index) {
        engine.request("download", {
            "id": downloads[index].id,
            "paused": ! downloads[index].paused
        });
    }

    // Copy into Music, or Stop Copy on a download that is being copied.
    function saveToMusic(index) {
        if (isCopying(downloads[index].id)) {
            engine.request("save", {
                "id": downloads[index].id,
                "stop": true
            });
        } else if (saveReq == "" && checkReq == "") {
            checkId = downloads[index].id;
            checkReq = engine.request("saved", {
                "id": checkId
            });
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
            "id": checkId
        });
    }

    // A download removed is dropped in place (a reload would make the list jump); one that
    // completed a song changes its row's count; a new one is not in the list yet: read it again.
    function onDownload(fields) {
        var copy = downloads;
        var at = -1;
        for (var i = 0; i < copy.length; i ++) {
            if (copy[i].id == fields.id) {
                at = i;
                break;
            }
        }
        if (at < 0) {
            if (fields.on) {
                refresh();
            }
        } else if (! fields.on) {
            copy.splice(at, 1);
            downloads = copy;
            rowModel.removeAt(at);
        } else {
            copy[at].total = fields.total;
            copy[at].offline = fields.offline;
            copy[at].paused = fields.paused ? true : false;
            downloads = copy;
            var row = rowModel.value(at);
            var type = fields.offline < fields.total ? "busy" : "whole";
            row.status = statusOf(copy[at]);
            row.done = fields.offline;
            row.offline = fields.offline >= fields.total && isSong(copy[at]);
            row.total = fields.total;
            row.paused = fields.paused ? true : false;
            if (row.rowType == type) {
                rowModel.replace(at, row);
            } else {
                // A row that changes type is made again (replace keeps the old component).
                row.rowType = type;
                rowModel.removeAt(at);
                rowModel.insert(at, row);
            }
        }
        recount();
    }

    function onReply(id, ok, result, code, message) {
        if (id != "" && id == page.listReq) {
            page.listReq = "";
            page.failed = ! ok;      // main.qml shows why
            if (ok) {
                page.fill(result);
            }
        } else if (id != "" && id == page.saveReq) {
            page.saveReq = "";
            if (ok) {
                notice.body = qsTr("Copying %n song(s) into Music.", "", result.total);
                notice.show();
            }
        } else if (id != "" && id == page.checkReq) {
            page.checkReq = "";
            if (ok) {
                page.decideSave(result.saved, result.total);
            }
        } else if (id != "" && id == page.savesReq) {
            page.savesReq = "";
            if (ok) {
                page.copies = result.items;
                page.markCopying();
            }
        } else if (id != "" && id == page.songReq) {
            page.songReq = "";
            if (ok && result.items && result.items.length > 0) {
                engine.request("play", {
                    "items": [ result.items[0] ],
                    "index": 0,
                    "radio": false
                });
            }
        }
    }

    // The list is read when the page is made, and again once the engine is back after a drop,
    // which also retries a failed read.
    function onEvent(name, fields) {
        if (name == "status") {
            page.refresh();
            page.askCopies();
        } else if (name == "download") {
            page.onDownload(fields);
        } else if (name == "save") {
            page.onSave(fields);
        }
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
    }

    onCreationCompleted: {
        engine.reply.connect(page.onReply);
        engine.event.connect(page.onEvent);
        thumbs.ready.connect(page.onThumb);
        page.refresh();
        page.askCopies();
    }

    Container {
        layout: StackLayout {
        }

        ConnectionBar {
        }
        Header {
            title: qsTr("Offline")
            subtitle: qsTr("%n item(s)", "", page.downloads.length)
        }
        Container {
            visible: page.copies.length > 0
            horizontalAlignment: HorizontalAlignment.Fill
            layout: StackLayout {
            }
            // The banner, then a line under it like the song rows' divider.
            Container {
                horizontalAlignment: HorizontalAlignment.Fill
                leftPadding: ui.du(2)
                rightPadding: ui.du(2)
                topPadding: ui.du(1)
                bottomPadding: ui.du(1)
                layout: StackLayout {
                    orientation: LayoutOrientation.LeftToRight
                }
                // Two lines, the heading small and grey, the copy on one line beside an X that stops it
                // (the user's screenshot of .151: the Stop button pushed the text onto three lines).
                Container {
                    verticalAlignment: VerticalAlignment.Center
                    layoutProperties: StackLayoutProperties {
                        spaceQuota: 1
                    }
                    Label {
                        text: qsTr("Copying into Music")
                        textStyle.fontSize: FontSize.Small
                        textStyle.color: Color.create("#969696")
                        bottomMargin: 0
                    }
                    Label {
                        text: page.copyText(page.copies)
                        topMargin: 0
                    }
                }
                ImageButton {
                    defaultImageSource: "asset:///images/ic_clear.png"
                    preferredWidth: ui.du(8)
                    preferredHeight: ui.du(8)
                    verticalAlignment: VerticalAlignment.Center
                    onClicked: {
                        page.stopCopies();
                    }
                }
            }
            Container {
                horizontalAlignment: HorizontalAlignment.Fill
                preferredHeight: 2
                background: Color.create("#262626")
            }
        }
        Container {
            visible: page.incomplete && ! page.failed
            horizontalAlignment: HorizontalAlignment.Fill
            leftPadding: ui.du(2)
            rightPadding: ui.du(2)
            topPadding: ui.du(1)
            bottomPadding: ui.du(2)
            Label {
                text: qsTr("Songs not offline yet wait for the network and for room in the song cache (Settings, cache size).")
                multiline: true
                textStyle.fontSize: FontSize.Small
                textStyle.textAlign: TextAlign.Center
                horizontalAlignment: HorizontalAlignment.Fill
            }
        }
        Container {
            visible: page.asked && page.downloads.length == 0 && ! page.failed
            horizontalAlignment: HorizontalAlignment.Fill
            leftPadding: ui.du(2)
            rightPadding: ui.du(2)
            topPadding: ui.du(1)
            bottomPadding: ui.du(2)
            Label {
                text: qsTr("Nothing offline yet. Open an album or a playlist and choose Make Available Offline, or choose it on a song: it is kept on the phone and plays without the network.")
                multiline: true
                textStyle.textAlign: TextAlign.Center
                horizontalAlignment: HorizontalAlignment.Fill
            }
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
            function removeDownload(index) {
                page.removeDownload(index);
            }

            function saveToMusic(index) {
                page.saveToMusic(index);
            }

            function pauseDownload(index) {
                page.pauseDownload(index);
            }

            function itemType(data, indexPath) {
                return data.rowType;
            }

            listItemComponents: [
                ListItemComponent {
                    type: "whole"
                    SongRow {
                        id: row
                        title: ListItemData.title
                        description: ListItemData.subtitle
                        status: ListItemData.status
                        offline: ListItemData.offline ? true : false
                        imageSource: ListItemData.image
                        contextActions: [
                            ActionSet {
                                title: ListItemData.title
                                subtitle: ListItemData.subtitle
                                ActionItem {
                                    //: copies the songs into the phone's Music folder; Stop Copy stops that copy
                                    title: ListItemData.copying ? qsTr("Stop Copy") : qsTr("Copy into Music")
                                    imageSource: "asset:///images/ic_download.png"
                                    onTriggered: {
                                        row.ListItem.view.saveToMusic(row.ListItem.indexPath[0]);
                                    }
                                }
                                ActionItem {
                                    title: qsTr("Remove from Offline")
                                    imageSource: "asset:///images/ic_clear.png"
                                    onTriggered: {
                                        row.ListItem.view.removeDownload(row.ListItem.indexPath[0]);
                                    }
                                }
                            }
                        ]
                    }
                },
                ListItemComponent {
                    // A download still fetching songs: the same row, with a bar of its songs offline.
                    type: "busy"
                    Container {
                        id: row
                        horizontalAlignment: HorizontalAlignment.Fill
                        StandardListItem {
                            title: ListItemData.title
                            description: ListItemData.subtitle
                            status: ListItemData.status
                            imageSource: ListItemData.image
                        }
                        Container {
                            horizontalAlignment: HorizontalAlignment.Fill
                            leftPadding: ui.du(2)
                            rightPadding: ui.du(2)
                            bottomPadding: ui.du(1)
                            ProgressIndicator {
                                fromValue: 0
                                toValue: ListItemData.total
                                value: ListItemData.done
                                horizontalAlignment: HorizontalAlignment.Fill
                            }
                        }
                        contextActions: [
                            ActionSet {
                                title: ListItemData.title
                                subtitle: ListItemData.subtitle
                                ActionItem {
                                    title: ListItemData.paused ? qsTr("Resume Offline") : qsTr("Pause Offline")
                                    imageSource: ListItemData.paused ? "asset:///images/ic_play.png" : "asset:///images/ic_pause.png"
                                    onTriggered: {
                                        row.ListItem.view.pauseDownload(row.ListItem.indexPath[0]);
                                    }
                                }
                                ActionItem {
                                    //: copies the songs into the phone's Music folder; Stop Copy stops that copy
                                    title: ListItemData.copying ? qsTr("Stop Copy") : qsTr("Copy into Music")
                                    imageSource: "asset:///images/ic_download.png"
                                    onTriggered: {
                                        row.ListItem.view.saveToMusic(row.ListItem.indexPath[0]);
                                    }
                                }
                                ActionItem {
                                    title: qsTr("Remove from Offline")
                                    imageSource: "asset:///images/ic_clear.png"
                                    onTriggered: {
                                        row.ListItem.view.removeDownload(row.ListItem.indexPath[0]);
                                    }
                                }
                            }
                        ]
                    }
                }
            ]

            onTriggered: {
                page.open(indexPath[0]);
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
            id: tracksPage
            source: "FavoritesPage.qml"
        }
    ]
}
