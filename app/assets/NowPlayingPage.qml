import bb.cascades 1.4
import bb.system 1.2
import bbmusic 1.0
import "quiet.js" as Quiet

// Now Playing, laid out as the stock BB10 player (measured from its screenshots on the Q10):
// title and artist, a row with the album and the Lyrics, Favorite, Repeat and Shuffle icons, the
// artwork (the lyrics take its place when on: LyricsView.qml) with the
// scrubber lying over its lower edge, and Previous / Play-Pause / Next on the action bar with
// Play-Pause as the Signature action. What YTMusicWP's player adds is in the action menu: the
// queue, the album, the artist, the track's radio, Share, the equalizer, Properties. (No Stop:
// Pause does that, the user, 2026-11-14.) A tap on the artwork opens the up-next view, as in the
// stock player (the user, 2026-12-08): a volume slider takes the title's row, the queue (UpNext.qml)
// fills the space and the artwork shrinks to a strip at the bottom over the scrubber, a tap on which closes it.
Page {
    id: page
    // The page is shown by taking the whole screen (present()), not pushed and not in a sheet: both
    // of those slide in from the right, and the user wanted it to come up from the strip.
    property variant hostPane       // the tab the strip was on: albums, artists and the queue open there
    property variant backScene      // what was on screen before: put back when this page leaves
    property bool leaving: false
    // The bar comes once the content is up: shown from the start, it took the tabs' place at a
    // stroke, before the page had risen (the user, 2026-11-21).
    actionBarVisibility: ChromeVisibility.Hidden
    property string infoReq: ""     // the track's ids are being asked for: it came without them
    property string infoFor: ""     // "album" or "artist": what to open with the answer
    property variant underPage      // the page the strip was on, its content faded out and its bar hidden: put back at the end
    property variant pendingPage    // a page asked for from here: pushed on hostPane once the tabs are back
    property string artFile: ""
    // While a finger is on the slider, and a moment after it lets go, the position updates leave it be.
    property bool dragging: false
    property bool setting: false
    property bool moved: false
    property double holdUntil: 0
    property bool favorite: false
    property string favId: ""       // the track the flag is for
    property string favReq: ""
    property string likeReq: ""
    property string likeSetReq: ""
    property bool liked: false      // on YouTube, for the signed-in account
    property string likeId: ""      // the track the flag is for
    property bool downloaded: false // the track is a download of its own (a song download, not an album's)
    property bool fetching: false   // that download is not whole yet: its action stops it
    property string dlId: ""        // the track the flag is for
    property string dlReq: ""
    property string dlSetReq: ""
    property string saveReq: ""         // Download or Stop Download (save to Music) in flight
    property bool saving: false         // the track is being saved to Music: the action then stops it
    property string savedReq: ""        // the question of whether its file is in Music, in flight
    property string savedId: ""         // the track the answer is for
    property int savedCount: -1         // 1 when the track's file is in Music (-1: not known yet)
    property string checkReq: ""        // the fresh `saved` a tap on Download asks before it decides, in flight
    property variant checkItem          // the track that tap was on, saved if the user confirms
    property int saveTotal: 0
    property bool signedIn: false
    property string accountReq: ""
    property bool lyricsOn: false   // stays on from song to song while this page lives
    property string lyricsReq: ""
    property string lyricsFor: ""   // the track the lyrics are for
    // The page asks the engine nothing until it has risen (the user, 2026-11-28: "the ui is
    // unrelated to that and can come up"); Favorite and Like wait for their answers, disabled.
    property bool risen: false
    // Swipe down to close (the user, 2026-12-03). Cascades has no swipe handler: the body's
    // touchCapture follows the finger. A swipe starts above the artwork, or on the artwork while the
    // lyrics are off and above the scrubber: the lyrics scroll and the scrubber seeks as before.
    property double artTop: 0       // the artwork's top in the body, which starts at the window's top
    property double scrubTop: 0     // the scrubber strip's top in the artwork
    property double swipeY: -1      // where the finger came down, -1: no swipe
    property double swipeX: 0
    property double swipeDy: 0      // how far down it has followed the finger
    // The up-next view: the queue in place of the artwork, a volume slider in place of the title.
    property bool upNext: false
    property double scrubH: 0       // the scrubber strip's height
    property bool volSetting: false // the slider is being set from the system's volume, not by a finger
    property bool volTouch: false   // a finger is on the volume slider

    function toggleFavorite() {
        if (! player.track.id)
            return;
        if (page.favorite) {
            engine.request("favorite", {
                "id": player.track.id,
                "on": false
            });
        } else {
            engine.request("favorite", {
                "item": player.track,
                "on": true
            });
        }
    }

    // Asks for the lyrics of the track now playing while the view is on; the id guard makes
    // repeated calls free.
    function askLyrics() {
        var id = player.track.id;
        if (! page.lyricsOn || ! id || id == page.lyricsFor) {
            return;
        }
        page.lyricsFor = id;
        lyricsView.clear("loading");
        page.lyricsReq = engine.request("lyrics", {
            "id": id
        });
        Quiet.add(page.lyricsReq);      // the view says it when there are none: no toast
    }

    function toggleUpNext() {
        page.upNext = ! page.upNext;
        if (page.upNext) {
            page.readVolume();
            volPoll.start();
        } else {
            volPoll.stop();
        }
    }

    // The slider follows the system's volume (the volume keys move it too), unless a finger is on it.
    function readVolume() {
        var v = player.volume();
        if (v >= 0 && ! page.volTouch) {
            page.volSetting = true;
            volume.value = v;
            page.volSetting = false;
        }
    }

    function toggleLyrics() {
        page.lyricsOn = ! page.lyricsOn;
        if (page.lyricsOn) {
            page.upNext = false;
            volPoll.stop();
            page.askLyrics();
            lyricsView.update(player.positionMs);
        }
    }

    // The position moves every 250 ms: the slider and the lit line.
    function onPosition() {
        sync();
        if (page.lyricsOn) {
            lyricsView.update(player.positionMs);
        }
    }

    function sync() {
        if (dragging || new Date().getTime() < holdUntil) {
            return;
        }
        setting = true;
        // A restored track may not know its length until it plays (Home's items come without it):
        // at the start, not at the end of a slider that runs to 1 (the user, 2026-11-27).
        slider.value = player.durationMs > 0 ? Math.min(player.positionMs, slider.toValue) : 0;
        setting = false;
    }

    function refreshArt() {
        artFile = thumbs.file(player.thumb, 544);
    }

    function onThumb(files, size) {
        var file = player.thumb ? files[player.thumb] : undefined;
        if (size == 544 && file) {
            artFile = file;
        }
    }

    // Asks whether the track now playing is a favorite; the id guard makes repeated calls free.
    function askFavorite() {
        var id = player.track.id;
        if (! page.risen || ! id || id == page.favId) {
            return;
        }
        page.favId = id;
        page.favorite = false;
        page.favReq = engine.request("favorite", {
            "id": id
        });
    }

    // Asks whether the track now playing has a download of its own; the id guard makes repeated
    // calls free. (The icon beside the album is for any downloaded track: player.offline.)
    function askDownload() {
        var id = player.track.id;
        if (! page.risen || ! id || id == page.dlId) {
            return;
        }
        page.dlId = id;
        page.downloaded = false;
        page.fetching = false;
        page.dlReq = engine.request("download", {
            "id": id
        });
    }

    // Asks whether the track now playing is in Music already; the id guard makes repeated calls free,
    // `again` skips it (a save of the track just ended). The last answer asked for is the one that counts.
    function askSaved(again) {
        var id = player.track.id;
        if (! page.risen || ! id || (id == page.savedId && ! again)) {
            return;
        }
        if (id != page.savedId) {
            page.savedCount = -1;
            page.saveTotal = 0;
            page.saving = false;
        }
        page.savedId = id;
        page.savedReq = engine.request("saved", {
            "item": player.track
        });
    }

    // A tap on Download, with the fresh answer: not in Music, save; it is, say so.
    function decideSave(saved, total) {
        if (total > 0 && saved >= total) {
            notice.body = qsTr("This song is already in Music.");
            notice.show();
        } else {
            startSave();
        }
    }

    function startSave() {
        saveReq = engine.request("save", {
            "item": checkItem
        });
    }

    function toggleDownload() {
        if (! player.track.id || page.dlId != player.track.id) {
            return;
        }
        if (player.offline && ! page.downloaded) {
            // held only by an album or playlist: nothing to remove here
            notice.body = qsTr("This song is offline with an album or playlist: remove that from Offline.");
            notice.show();
        } else if (page.downloaded) {
            page.dlSetReq = engine.request("download", {
                "id": player.track.id,
                "on": false
            });
        } else {
            page.dlSetReq = engine.request("download", {
                "item": player.track,
                "on": true
            });
        }
    }

    // Asks YouTube whether the account likes the track now playing; nothing to ask when signed out.
    function askLike() {
        var id = player.track.id;
        if (! page.risen || ! id || ! page.signedIn || id == page.likeId) {
            return;
        }
        page.likeId = id;
        page.liked = false;
        page.likeReq = engine.request("like", {
            "id": id
        });
    }

    function onPlayer() {
        refreshArt();
        sync();
        askFavorite();
        askDownload();
        askSaved(false);
        askLike();
        askLyrics();
    }

    function onReply(id, ok, result, code, message) {
        if (id == "") {
            return;
        }
        if (id == page.infoReq) {
            page.infoReq = "";
            if (ok) {       // a failure is main.qml's to show
                var found = page.infoFor == "album" ? result.album_id : result.artist_id;
                if (found) {
                    if (page.infoFor == "album") {
                        page.openAlbum(found);
                    } else {
                        page.openArtist(found);
                    }
                } else {
                    notice.body = page.infoFor == "album" ? qsTr("This track has no album page.") : qsTr("This artist has no page.");
                    notice.show();
                }
            }
        } else if (id == page.lyricsReq) {
            page.lyricsReq = "";
            if (ok && result.id == page.lyricsFor) {
                lyricsView.load(result);
                lyricsView.update(player.positionMs);
            } else if (! ok) {
                lyricsView.clear(code == "not_found" ? "none" : "error");
            }
        } else if (id == page.favReq) {
            page.favReq = "";
            page.favorite = ok && result.on && result.id == page.favId;
        } else if (id == page.dlReq) {
            page.dlReq = "";
            page.downloaded = ok && result.on && result.id == page.dlId;
            page.fetching = page.downloaded && result.offline < result.total;
        } else if (id == page.saveReq) {
            page.saveReq = "";
            if (ok && result.total !== undefined) {      // the start's answer; a stop's has `stopped`
                page.saving = result.id == player.track.id;
                notice.body = qsTr("Downloading %n song(s) to Music.", "", result.total);
                notice.show();
            } else if (ok && ! result.stopped) {         // nothing was saving
                page.saving = false;
            }
        } else if (id == page.savedReq) {
            page.savedReq = "";
            if (ok && result.id == page.savedId) {
                page.savedCount = result.saved;
                page.saveTotal = result.total;
            }
        } else if (id == page.checkReq) {
            page.checkReq = "";
            if (ok) {
                if (result.id == page.savedId) {
                    page.savedCount = result.saved;
                    page.saveTotal = result.total;
                }
                page.decideSave(result.saved, result.total);
            }
        } else if (id == page.dlSetReq) {
            page.dlSetReq = "";
            if (ok) {
                if (result.id == page.dlId) {
                    page.downloaded = result.on;
                    page.fetching = result.on && result.offline < result.total;
                }
                notice.body = result.on ? qsTr("Making it available offline.") : qsTr("Removed from Offline.");
                notice.show();
            }
        } else if (id == page.accountReq) {
            page.accountReq = "";
            page.signedIn = ok && result.state == "in";
            page.askLike();
        } else if (id == page.likeReq) {
            page.likeReq = "";
            if (ok && result.id == page.likeId) {
                page.liked = result.on;
            }
        } else if (id == page.likeSetReq) {
            page.likeSetReq = "";
            if (ok) {
                if (result.id == page.likeId) {
                    page.liked = result.on;
                }
                notice.body = result.on ? qsTr("Liked on YouTube") : qsTr("Like removed on YouTube");
                notice.show();
            }
        }
    }

    function onEvent(name, fields) {
        if (name == "favorite" && fields.id == page.favId) {
            page.favorite = fields.on;
        } else if (name == "download" && fields.id == page.dlId) {
            page.downloaded = fields.on;
            page.fetching = fields.on && fields.offline < fields.total;
        } else if (name == "save" && fields.id == player.track.id && fields.done + fields.failed >= fields.total) {
            page.saving = false;      // over, or stopped: the file may be in Music now
            page.askSaved(true);
        } else if (name == "account") {
            page.signedIn = fields.state == "in";
            page.likeId = "";
            page.liked = false;
            page.askLike();
        } else if (name == "status" && page.risen) {
            page.accountReq = engine.request("account", {});
            page.likeId = "";       // asked again once the account has answered
            page.favId = "";
            page.askFavorite();
            page.dlId = "";
            page.askDownload();
            page.savedId = "";
            page.askSaved(false);
            page.lyricsFor = "";    // the engine may have restarted: ask again
            page.askLyrics();
        }
    }

    function cycleRepeat() {
        engine.request("repeat", {
            "mode": player.repeat == "off" ? "all" : (player.repeat == "all" ? "one" : "off")
        });
    }

    // A track from the account's lists has no album or artist id: the engine asks YouTube Music.
    function lookup(what) {
        if (! player.track.id || infoReq != "") {
            return;
        }
        infoFor = what;
        infoReq = engine.request("info", {
            "id": player.track.id
        });
    }

    function viewAlbum() {
        if (! hostPane) {
            return;
        }
        if (! player.track.album_id) {
            lookup("album");
            return;
        }
        openAlbum(player.track.album_id);
    }

    function openAlbum(id) {
        var p = albumPage.createObject();
        p.navPane = hostPane;
        p.browseId = id;
        openBelow(p);
    }

    function viewArtist() {
        if (! hostPane) {
            return;
        }
        if (! player.track.artist_id) {
            lookup("artist");
            return;
        }
        openArtist(player.track.artist_id);
    }

    function openArtist(id) {
        var p = shelfPage.createObject();
        p.navPane = hostPane;
        p.browseId = id;
        openBelow(p);
    }

    function showQueue() {
        if (hostPane) {
            var p = queuePage.createObject();
            p.navPane = hostPane;
            p.pushed = true;
            openBelow(p);
        }
    }

    // Takes the screen: the tabs go at once and the player's content rises from the bottom as it
    // fades in (the user, 2026-11-21: "growing to fill the screen", "an opacity animation").
    function present() {
        backScene = Application.scene;
        Application.scene = page;
        riseIn.play();
    }

    // The end of a swipe down: it closes the page, or the page springs back.
    function endSwipe(close) {
        swipeStill.stop();
        page.swipeY = -1;
        page.swipeDy = 0;
        if (close) {
            page.leave();     // sinks on from where the finger left it
        } else {
            body.translationY = 0;
        }
    }

    // Close: the content sinks and fades, then the tabs are back.
    function leave() {
        if (! leaving) {
            leaving = true;
            page.actionBarVisibility = ChromeVisibility.Hidden;
            sinkOut.play();
        }
    }

    // An album, an artist or the queue: this page leaves first, then that one is pushed on the tab.
    // Not at once: giving the scene back from inside an action's own handler, with a page pushed
    // on a pane that was off the screen, closed the app (1.0.1.65, Queue).
    function openBelow(p) {
        pendingPage = p;
        leave();
    }

    // The end of the sinking: the tabs are back, and this page is done with.
    function leaveNow() {
        if (backScene) {
            Application.scene = backScene;
            backScene = undefined;
            if (underPage) {
                if (underPage.content) {
                    underPage.content.opacity = 1;
                }
                underPage.actionBarVisibility = ChromeVisibility.Default;
            }
            if (pendingPage && hostPane) {
                hostPane.push(pendingPage);
            }
            cleanup();
            page.destroy();
        }
    }

    // Called when the page leaves the screen.
    // One try each: a disconnect that throws must not leave the others connected.
    function cleanup() {
        volPoll.stop();
        if (upNextView.control) {
            upNextView.control.cleanup();
        }
        try {
            player.positionChanged.disconnect(page.onPosition);
        } catch (e0) {
        }
        try {
            player.changed.disconnect(page.onPlayer);
        } catch (e1) {
        }
        try {
            thumbs.ready.disconnect(page.onThumb);
        } catch (e2) {
        }
        try {
            engine.reply.disconnect(page.onReply);
        } catch (e3) {
        }
        try {
            engine.event.disconnect(page.onEvent);
        } catch (e4) {
        }
    }

    onCreationCompleted: {
        player.positionChanged.connect(page.onPosition);
        player.changed.connect(page.onPlayer);
        thumbs.ready.connect(page.onThumb);
        engine.reply.connect(page.onReply);
        engine.event.connect(page.onEvent);
        engine.note("player: made");
        page.onPlayer();    // the art and the slider now; the questions once the page is up
    }


    // The drawer from the top: each scene has its own (the tabs' one is empty here), and four
    // actions fit beside nothing else (the user, 2026-11-27: "move … inside there when in now playing").
    Menu.definition: MenuDefinition {
        // On screen: Radio, Album, Artist, Docked Mode (the user, 2026-11-27). The drawer puts the
        // first action in the left corner, the second in the right one, the rest between them in
        // order: so Docked Mode is second here (1.0.3.93, in list order, showed Radio, Artist, Dock, Album).
        actions: [
            ActionItem {
                title: qsTr("Start Radio")
                imageSource: "asset:///images/ic_radio.png"
                enabled: player.track.kind != "episode"
                onTriggered: {
                    if (player.track.id) {
                        engine.request("radio", {});
                    }
                }
            },
            ActionItem {
                title: qsTr("Docked Mode")
                imageSource: "asset:///images/ic_tv.png"
                onTriggered: {
                    // The root owns the definition (backScene is the TabbedPane).
                    if (page.backScene && page.backScene.dock) {
                        page.backScene.dock(false);
                    }
                }
            },
            ActionItem {
                title: player.track.kind == "episode" ? qsTr("View Podcast") : qsTr("View Album")
                imageSource: "asset:///images/ic_album.png"
                onTriggered: {
                    page.viewAlbum();
                }
            },
            ActionItem {
                title: qsTr("View Artist")
                imageSource: "asset:///images/ic_artist.png"
                onTriggered: {
                    page.viewArtist();
                }
            }
        ]
    }

    // The letters of the actions now in the drawer, kept.
    shortcuts: [
        // The Classic's Back key: no pane here to take it, so it closes the player as Close does
        // (the user, 2026-11-28). Not SystemShortcuts.PreviousSection, the same key code: that
        // one never fired, and the system put the app in the background (1.0.3.115).
        DeviceShortcut {
            type: DeviceShortcuts.BackTap
            onTriggered: {
                page.leave();
            }
        },
        Shortcut {
            key: "A"
            onTriggered: {
                page.viewAlbum();
            }
        },
        Shortcut {
            key: "D"
            onTriggered: {
                if (page.backScene && page.backScene.dock) {
                    page.backScene.dock(false);
                }
            }
        }
    ]

    // Letter shortcuts are safe here: no text field on this page.
    actions: [
        ActionItem {
            title: qsTr("Previous")
            imageSource: "asset:///images/ic_previous.png"
            ActionBar.placement: ActionBarPlacement.OnBar
            shortcuts: Shortcut {
                key: "P"
            }
            onTriggered: {
                engine.request("prev", {});
            }
        },
        ActionItem {
            //: verbs, the button that pauses or starts playback
            title: player.playing ? qsTr("Pause") : qsTr("Play")
            imageSource: player.playing ? "asset:///images/ic_pause.png" : "asset:///images/ic_play.png"
            ActionBar.placement: ActionBarPlacement.Signature
            shortcuts: Shortcut {
                key: "Space"
            }
            onTriggered: {
                engine.request("toggle", {});
            }
        },
        ActionItem {
            title: qsTr("Next")
            imageSource: "asset:///images/ic_next.png"
            ActionBar.placement: ActionBarPlacement.OnBar
            shortcuts: Shortcut {
                key: "N"
            }
            onTriggered: {
                engine.request("next", {});
            }
        },
        ActionItem {
            title: qsTr("Queue")
            imageSource: "asset:///images/ic_queue.png"
            ActionBar.placement: ActionBarPlacement.InOverflow
            shortcuts: Shortcut {
                key: "Q"
            }
            onTriggered: {
                page.showQueue();
            }
        },
        ActionItem {
            title: page.favorite ? qsTr("Remove from Favorites") : qsTr("Add to Favorites")
            imageSource: "asset:///images/ic_favorite.png"
            enabled: page.favId != "" && page.favReq == ""
            ActionBar.placement: ActionBarPlacement.InOverflow
            shortcuts: Shortcut {
                key: "F"
            }
            onTriggered: {
                page.toggleFavorite();
            }
        },
        ActionItem {
            // A download of this song alone, apart from any album's: it says what a tap will do. Stop
            // and Remove send the same request: a download stopped is removed.
            title: ! page.downloaded && ! player.offline ? qsTr("Make Available Offline") : ! page.downloaded ? qsTr("Remove from Offline") : page.fetching ? qsTr("Stop Download") : qsTr("Remove from Offline")
            imageSource: "asset:///images/ic_offline.png"
            enabled: page.dlId != "" && page.dlReq == "" && page.dlSetReq == ""
            ActionBar.placement: ActionBarPlacement.InOverflow
            onTriggered: {
                page.toggleDownload();
            }
        },
        ActionItem {
            property bool all: page.savedCount >= 0 && page.saveTotal > 0 && page.savedCount >= page.saveTotal   // the file is in Music
            //: copies the song into the phone's Music folder: Download, Stop Download (stops that copy), Downloaded (the song is there)
            title: page.saving ? qsTr("Stop Download") : all ? qsTr("Downloaded") : qsTr("Download")
            imageSource: "asset:///images/ic_download.png"
            enabled: player.track.id != undefined && player.track.id != "" && page.saveReq == "" && page.checkReq == ""
            ActionBar.placement: ActionBarPlacement.InOverflow
            onTriggered: {
                if (page.saving) {
                    page.saveReq = engine.request("save", {
                        "item": player.track,
                        "stop": true
                    });
                } else {
                    page.checkItem = player.track;
                    page.checkReq = engine.request("saved", {
                        "item": player.track
                    });
                }
            }
        },
        ActionItem {
            // One action for both (the user, 2026-11-20): it says what a tap will do.
            title: page.liked ? qsTr("Remove Like on YouTube") : qsTr("Like on YouTube")
            imageSource: "asset:///images/ic_like.png"
            enabled: page.signedIn && page.likeId != "" && page.likeReq == "" && page.likeSetReq == ""
            ActionBar.placement: ActionBarPlacement.InOverflow
            onTriggered: {
                if (player.track.id) {
                    page.likeSetReq = engine.request("like", {
                        "id": player.track.id,
                        "on": ! (page.liked && page.likeId == player.track.id)
                    });
                }
            }
        },
        InvokeActionItem {
            ActionBar.placement: ActionBarPlacement.InOverflow
            query {
                mimeType: "text/plain"
                invokeActionId: "bb.action.SHARE"
            }
            onTriggered: {
                data = "https://music.youtube.com/watch?v=" + player.track.id;
            }
        },
        ActionItem {
            title: player.eq == "off" || player.eq == "" ? qsTr("Equalizer (Off)") : qsTr("Equalizer (On)")
            imageSource: "asset:///images/ic_equalizer.png"
            ActionBar.placement: ActionBarPlacement.InOverflow
            onTriggered: {
                var sheet = eqSheet.createObject();
                if (sheet) {
                    sheet.show();
                }
            }
        },
        ActionItem {
            title: qsTr("Properties")
            imageSource: "asset:///images/ic_info.png"
            ActionBar.placement: ActionBarPlacement.InOverflow
            shortcuts: Shortcut {
                key: "I"
            }
            onTriggered: {
                info.show(player.track);
            }
        }
    ]

    Container {
        id: body
        layout: StackLayout {
        }
        background: Color.Black
        onTouchCapture: {
            if (page.leaving || ! page.risen) {
                return;
            }
            if (event.touchType == TouchType.Down) {
                var y = event.windowY;
                page.swipeY = page.upNext ? -1 : (y < page.artTop || (! page.lyricsOn && y < page.artTop + page.scrubTop)) ? y : -1;
                page.swipeX = event.windowX;
            } else if (page.swipeY >= 0) {
                var dy = event.windowY - page.swipeY;
                var dx = Math.abs(event.windowX - page.swipeX);
                if (event.touchType == TouchType.Move) {
                    // down and mostly vertical: the page follows the finger
                    page.swipeDy = dy > 0 && dx < dy ? dy : 0;
                    body.translationY = page.swipeDy;
                    // A finger held down to the bottom edge sent no Up (it left the page, 1.0.3.156:
                    // "it sticks"): past a third of the screen it closes now, and a finger that stops
                    // with no Up is taken as let go.
                    if (page.swipeDy > ui.du(40)) {
                        page.endSwipe(true);
                    } else {
                        swipeStill.start();
                    }
                } else {
                    // Up or Cancel (a finger that reaches the screen's edge ends in Cancel: the page
                    // bounced back on long swipes in 1.0.3.156): how far it followed decides
                    page.endSwipe(page.swipeDy > ui.du(15));
                }
            }
        }
        animations: [
            ParallelAnimation {
                id: riseIn
                TranslateTransition {
                    fromY: ui.du(50)
                    toY: 0
                    duration: 350
                    easingCurve: StockCurve.CubicOut
                }
                FadeTransition {
                    fromOpacity: 0
                    toOpacity: 1
                    duration: 350
                }
                onEnded: {
                    page.actionBarVisibility = ChromeVisibility.Default;
                    engine.note("player: up");
                    page.risen = true;
                    page.accountReq = engine.request("account", {});    // then the Like
                    page.askFavorite();
                    page.askDownload();
                    page.askSaved(false);
                    page.askLyrics();
                }
            },
            ParallelAnimation {
                id: sinkOut
                TranslateTransition {
                    toY: ui.du(50)
                    duration: 220
                    easingCurve: StockCurve.CubicIn
                }
                FadeTransition {
                    toOpacity: 0
                    duration: 220
                }
                onEnded: {
                    page.leaveNow();
                }
            }
        ]

        // Title and artist: 10 du on the Q10. Close sits at their right: on the bar it pushed
        // Previous / Play / Next off their usual places (the user, 2026-11-27).
        Container {
            visible: ! page.upNext
            leftPadding: ui.du(2)
            rightPadding: ui.du(1)
            topPadding: ui.du(0.5)
            bottomPadding: ui.du(0.5)
            layout: StackLayout {
                orientation: LayoutOrientation.LeftToRight
            }
            Container {
                verticalAlignment: VerticalAlignment.Center
                layoutProperties: StackLayoutProperties {
                    spaceQuota: 1
                }
                Label {
                    text: player.title
                    textStyle.fontSize: FontSize.Large
                    textStyle.color: Color.White
                    bottomMargin: 0
                }
                Label {
                    text: player.state == "loading" ? qsTr("Loading...") : player.artist
                    textStyle.fontSize: FontSize.Small
                    textStyle.color: Color.create("#969696")
                    topMargin: 0
                }
            }
            ImageButton {
                defaultImageSource: "asset:///images/ic_expand_down.png"
                accessibility.name: qsTr("Close")
                preferredWidth: ui.du(6)        // 8 du was too big beside the title (the user, 2026-11-27)
                preferredHeight: ui.du(6)
                verticalAlignment: VerticalAlignment.Center
                onClicked: {
                    page.leave();
                }
            }
        }
        // The volume, in the title's place while the queue is up: the system's media volume, as the keys move it.
        Container {
            visible: page.upNext
            preferredHeight: ui.du(10)
            leftPadding: ui.du(2)
            rightPadding: ui.du(1)
            topPadding: ui.du(0.5)
            bottomPadding: ui.du(0.5)
            layout: StackLayout {
                orientation: LayoutOrientation.LeftToRight
            }
            ImageView {
                imageSource: "asset:///images/ic_volume_low.png"
                preferredWidth: ui.du(6)
                preferredHeight: ui.du(6)
                verticalAlignment: VerticalAlignment.Center
            }
            Slider {
                id: volume
                fromValue: 0
                toValue: 100
                verticalAlignment: VerticalAlignment.Center
                layoutProperties: StackLayoutProperties {
                    spaceQuota: 1
                }
                onTouch: {
                    if (event.touchType == TouchType.Down) {
                        page.volTouch = true;
                    } else if (event.touchType == TouchType.Up || event.touchType == TouchType.Cancel) {
                        page.volTouch = false;
                    }
                }
                // Only under a finger: a value the slider sets by itself must never mute the phone.
                onImmediateValueChanged: {
                    if (page.volTouch && ! page.volSetting) {
                        player.setVolume(immediateValue);
                    }
                }
            }
            ImageView {
                imageSource: "asset:///images/ic_volume_high.png"
                preferredWidth: ui.du(6)
                preferredHeight: ui.du(6)
                verticalAlignment: VerticalAlignment.Center
            }
        }
        Container {
            horizontalAlignment: HorizontalAlignment.Fill
            preferredHeight: ui.px(2)
            background: Color.create("#323232")
        }
        // The album, and the two modes at the right as in the stock player.
        Container {
            leftPadding: ui.du(2)
            rightPadding: ui.du(1)
            preferredHeight: ui.du(9.5)
            layout: StackLayout {
                orientation: LayoutOrientation.LeftToRight
            }
            Label {
                text: player.album
                textStyle.fontSize: FontSize.Large
                textStyle.color: Color.White
                verticalAlignment: VerticalAlignment.Center
                layoutProperties: StackLayoutProperties {
                    spaceQuota: 1
                }
                gestureHandlers: TapHandler {
                    onTapped: {
                        page.viewAlbum();
                    }
                }
            }
            // The track is on the phone (a download of its own or of a list): a mark, not a button.
            ImageView {
                imageSource: "asset:///images/ic_offline.png"
                visible: player.offline
                preferredWidth: ui.du(6)
                preferredHeight: ui.du(6)
                verticalAlignment: VerticalAlignment.Center
            }
            // The lyrics take the artwork's place; lit while they are on.
            ImageButton {
                defaultImageSource: "asset:///images/ic_lyrics.png"
                accessibility.name: page.lyricsOn ? qsTr("Hide Lyrics") : qsTr("Show Lyrics")
                opacity: page.lyricsOn ? 1.0 : 0.4
                preferredWidth: ui.du(8)
                preferredHeight: ui.du(8)
                verticalAlignment: VerticalAlignment.Center
                onClicked: {
                    page.toggleLyrics();
                }
            }
            // A toggle beside Repeat (the user, 2026-11-27): lit when the track is a favourite.
            ImageButton {
                defaultImageSource: "asset:///images/ic_favorite.png"
                accessibility.name: page.favorite ? qsTr("Remove from Favorites") : qsTr("Add to Favorites")
                opacity: page.favorite ? 1.0 : 0.4
                enabled: page.favId != "" && page.favReq == ""
                preferredWidth: ui.du(8)
                preferredHeight: ui.du(8)
                verticalAlignment: VerticalAlignment.Center
                onClicked: {
                    page.toggleFavorite();
                }
            }
            ImageButton {
                defaultImageSource: player.repeat == "one" ? "asset:///images/ic_repeat_one.png" : "asset:///images/ic_repeat.png"
                opacity: player.repeat == "off" ? 0.4 : 1.0
                preferredWidth: ui.du(8)
                preferredHeight: ui.du(8)
                verticalAlignment: VerticalAlignment.Center
                onClicked: {
                    page.cycleRepeat();
                }
            }
            // A toggle, as in the stock player (the user, 2026-11-14): on shuffles what is still to
            // come, off puts the queue back in its order.
            ImageButton {
                defaultImageSource: "asset:///images/ic_shuffle.png"
                opacity: player.shuffle ? 1.0 : 0.4
                preferredWidth: ui.du(8)
                preferredHeight: ui.du(8)
                verticalAlignment: VerticalAlignment.Center
                onClicked: {
                    engine.request("shuffle", {
                        "on": ! player.shuffle
                    });
                }
            }
        }

        // The queue, made once the page has risen so its rows are there at the first tap (made on
        // that tap, it came up empty for the engine's 0.6 s answer, the user, 2026-12-08).
        ControlDelegate {
            id: upNextView
            delegateActive: page.risen
            visible: page.upNext
            horizontalAlignment: HorizontalAlignment.Fill
            verticalAlignment: VerticalAlignment.Fill
            layoutProperties: StackLayoutProperties {
                spaceQuota: 1
            }
            sourceComponent: ComponentDefinition {
                UpNext {
                    horizontalAlignment: HorizontalAlignment.Fill
                    verticalAlignment: VerticalAlignment.Fill
                }
            }
        }

        // The artwork fills what is left; the scrubber lies over its lower edge. In the up-next
        // view it is a strip at the bottom with the scrubber, no lyrics.
        Container {
            layout: DockLayout {
            }
            // The strip keeps the scrubber (the user, 2026-12-08), with 14 du of artwork above it to tap.
            minHeight: page.upNext ? ui.du(14) + page.scrubH : 0
            maxHeight: page.upNext ? ui.du(14) + page.scrubH : 100000
            attachedObjects: [
                LayoutUpdateHandler {
                    id: artFrame
                    onLayoutFrameChanged: {
                        page.artTop = layoutFrame.y;
                    }
                }
            ]
            background: Color.create("#262626")
            horizontalAlignment: HorizontalAlignment.Fill
            layoutProperties: StackLayoutProperties {
                spaceQuota: page.upNext ? -1 : 1
            }
            ImageView {
                imageSource: page.artFile != "" ? page.artFile : "asset:///images/art_none_large.png"
                scalingMethod: ScalingMethod.AspectFill
                loadEffect: ImageViewLoadEffect.None
                horizontalAlignment: HorizontalAlignment.Fill
                verticalAlignment: VerticalAlignment.Fill
                gestureHandlers: TapHandler {
                    onTapped: {
                        page.toggleUpNext();
                    }
                }
            }
            LyricsView {
                id: lyricsView
                visible: page.lyricsOn && ! page.upNext
                onSeekTo: {
                    engine.request("seek", {
                        "ms": ms
                    });
                }
            }
            ActivityIndicator {
                running: player.state == "loading"
                visible: player.state == "loading" && ! page.upNext
                horizontalAlignment: HorizontalAlignment.Center
                verticalAlignment: VerticalAlignment.Center
                preferredWidth: ui.du(12)
                preferredHeight: ui.du(12)
            }
            Container {
                horizontalAlignment: HorizontalAlignment.Fill
                verticalAlignment: VerticalAlignment.Bottom
                background: Color.create("#b0000000")
                leftPadding: ui.du(2)
                rightPadding: ui.du(2)
                topPadding: ui.du(1)
                bottomPadding: ui.du(1.5)
                attachedObjects: [
                    LayoutUpdateHandler {
                        onLayoutFrameChanged: {
                            lyricsView.bottomSpace = layoutFrame.height;
                            page.scrubH = layoutFrame.height;
                            page.scrubTop = layoutFrame.y;
                        }
                    }
                ]
                Slider {
                    id: slider
                    fromValue: 0
                    toValue: Math.max(player.durationMs, 1)
                    // A seek is sent for a finger only. The value also changes when the page sets it and
                    // when toValue moves with the track's length: seeking on valueChanged restarted the
                    // song each time this page opened (0.1.0.4).
                    onTouch: {
                        if (event.touchType == TouchType.Down) {
                            page.dragging = true;
                            page.moved = false;
                        } else if (event.touchType == TouchType.Up || event.touchType == TouchType.Cancel) {
                            if (page.dragging && page.moved) {
                                page.holdUntil = new Date().getTime() + 800;
                                engine.request("seek", {
                                    "ms": Math.round(slider.immediateValue)
                                });
                            }
                            page.dragging = false;
                        }
                    }
                    onImmediateValueChanged: {
                        if (page.dragging && ! page.setting) {
                            page.moved = true;
                        }
                    }
                }
                Container {
                    layout: StackLayout {
                        orientation: LayoutOrientation.LeftToRight
                    }
                    Label {
                        text: player.fmt(page.dragging ? slider.immediateValue : player.positionMs)
                        textStyle.fontSize: FontSize.XSmall
                        textStyle.color: Color.White
                        layoutProperties: StackLayoutProperties {
                            spaceQuota: 1
                        }
                    }
                    // What is left, as the stock player counts it.
                    Label {
                        text: player.durationMs > 0 ? "-" + player.fmt(Math.max(0, player.durationMs - (page.dragging ? slider.immediateValue : player.positionMs))) : ""
                        textStyle.fontSize: FontSize.XSmall
                        textStyle.color: Color.create("#969696")
                    }
                }
            }
        }
    }

    attachedObjects: [
        Timer {
            id: volPoll         // the system's volume, now and then, while the queue is up
            interval: 500
            onTimeout: {
                page.readVolume();
            }
        },
        Timer {
            id: swipeStill      // a swipe whose finger stopped and sent no Up
            singleShot: true
            interval: 800
            onTimeout: {
                if (page.swipeY >= 0) {
                    page.endSwipe(page.swipeDy > ui.du(15));
                }
            }
        },
        // albumPage, queuePage and shelfPage are the strip's (MiniPlayer.qml): a page made from a
        // definition of this one lost its context when this page was destroyed, and its first
        // script call crashed the app (1.0.1.75 on the Passport, View Album, 2026-11-27).
        ComponentDefinition {
            id: eqSheet
            source: "EqSheet.qml"
        },
        TrackInfo {
            id: info
        },
        SystemToast {
            id: notice
            autoUpdateEnabled: true
        }
    ]
}
