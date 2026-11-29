.pragma library
// What a music.youtube.com link opens (main.qml's openLink(), fed by src/Links.h). Kept out of
// the QML so that node can run it (app/tests/links_test.js). Plain ES5: QML's JavaScript is Qt 4.8's.

function param(query, name) {
    var parts = query.split("&");
    for (var i = 0; i < parts.length; ++i) {
        var eq = parts[i].indexOf("=");
        if (eq > 0 && parts[i].substring(0, eq) == name) {
            try {
                return decodeURIComponent(parts[i].substring(eq + 1).replace(/\+/g, " "));
            } catch (e) {
                return "";     // a malformed %-escape
            }
        }
    }
    return "";
}

// {kind, id}, or null for a link that names nothing to open (the home page: the app just comes up).
// kind "song": id a video id; "album": a browse id AlbumPage opens (album MPRE…, playlist VL…,
// show MPSP…); "artist": a channel id (UC…); "search": the words.
function parse(url) {
    var m = /^https?:\/\/music\.youtube\.com(\/[^?#]*)?(?:\?([^#]*))?/i.exec(url ? String(url) : "");
    if (! m) {
        return null;
    }
    var path = (m[1] || "").replace(/\/+$/, "");
    var query = m[2] || "";
    var seg = path.split("/");      // ["", "browse", "MPRE…"]
    var v = param(query, "v");
    var list = param(query, "list");
    if (path == "/watch" && v) {
        return { kind: "song", id: v };
    }
    if ((path == "/watch" || path == "/playlist") && list) {
        return { kind: "album", id: "VL" + list };
    }
    if ((seg[1] == "browse" || seg[1] == "channel") && seg[2]) {
        return { kind: /^UC/.test(seg[2]) ? "artist" : "album", id: seg[2] };
    }
    if (path == "/search" && param(query, "q")) {
        return { kind: "search", id: param(query, "q") };
    }
    return null;
}
