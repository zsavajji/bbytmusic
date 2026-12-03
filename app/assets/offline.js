.pragma library
// The "downloaded" icon on a song row: each row of a page's model carries `offline` (a bool, the
// row's SongRow draws the icon from it). `refresh` brings it up to date after downloads came or
// went; `player` is passed in: a library script has no context of its own.

// `model`'s rows that carry an `id`: the ones whose `offline` is out of date are replaced in place
// (a rebuilt list would jump).
function refresh(model, player) {
    for (var i = 0; i < model.size(); i ++) {
        var row = model.value(i);
        if (! row.id) {
            continue;
        }
        var now = player.isOffline(row.id);
        if (! row.offline !== ! now) {
            row.offline = now;
            model.replace(i, row);
        }
    }
}

// The row menu's one action on a song: a download of its own is removed, a song only an album or
// playlist holds is told so (that one is removed there), any other is made available offline.
// The three messages are the page's own qsTr strings (a library script cannot translate).
function toggle(item, engine, player, notice, added, removed, held) {
    if (player.isOwnOffline(item.id)) {
        engine.request("download", {
            "id": item.id,
            "on": false
        });
        notice.body = removed;
    } else if (player.isOffline(item.id)) {
        notice.body = held;
    } else {
        engine.request("download", {
            "item": item,
            "on": true
        });
        notice.body = added;
    }
    notice.show();
}
