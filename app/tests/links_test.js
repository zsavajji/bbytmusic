// node app/tests/links_test.js — checks app/assets/links.js, what a music.youtube.com link opens.
var fs = require("fs"), path = require("path"), vm = require("vm"), assert = require("assert");
var L = {};
vm.runInNewContext(fs.readFileSync(path.join(__dirname, "..", "assets", "links.js"), "utf8").replace(".pragma library", ""), L);

function is(url, want) {
    assert.strictEqual(JSON.stringify(L.parse(url)), JSON.stringify(want), url);
}

is("https://music.youtube.com/watch?v=dQw4w9WgXcQ&si=abc", { kind: "song", id: "dQw4w9WgXcQ" });
is("http://music.youtube.com/watch?list=RDAMVMx&v=abc123", { kind: "song", id: "abc123" });
is("https://music.youtube.com/playlist?list=OLAK5uy_abc", { kind: "album", id: "VLOLAK5uy_abc" });
is("https://music.youtube.com/watch?list=PLxyz", { kind: "album", id: "VLPLxyz" });
is("https://music.youtube.com/browse/MPREb_abc", { kind: "album", id: "MPREb_abc" });
is("https://music.youtube.com/browse/MPSPPLabc/", { kind: "album", id: "MPSPPLabc" });
is("https://music.youtube.com/channel/UCabc?feature=share", { kind: "artist", id: "UCabc" });
is("https://music.youtube.com/browse/UCabc", { kind: "artist", id: "UCabc" });
is("https://MUSIC.youtube.com/search?q=daft+punk%20live", { kind: "search", id: "daft punk live" });
is("https://music.youtube.com/search?q=%E0%A4", null);         // malformed escape: nothing to search
is("https://music.youtube.com/", null);
is("https://music.youtube.com", null);
is("https://music.youtube.com/watch", null);
is("https://www.youtube.com/watch?v=abc", null);               // YouTube's own links are Tube's
is("https://music.youtube.com.evil.example/watch?v=abc", null);
is("", null);
is(undefined, null);
console.log("links_test: ok");
