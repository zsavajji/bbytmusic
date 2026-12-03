// The downloads through a real Engine and its socket, with no network: the lists come from a fake
// reader, the downloader reads a slow fake source, so shutdown must cut it short. A complete download
// needs the real cache behind the source, which this seam bypasses: not covered here.
#include <sys/stat.h>

#include <atomic>
#include <cstdlib>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#include "audio/null_sink.h"
#include "check.h"
#include "engine/client.h"
#include "engine/engine.h"
#include "player/support.h"

using namespace bbm;
using etest::Client;
using etest::is_ev;
using etest::parse;

namespace {

std::string g_dir;
std::atomic<bool> g_flipped{false};   // the playlist has changed on YouTube's side
std::mutex g_opened_mu;
std::vector<std::string> g_opened;    // the tracks the downloader opened a source for

Item song(const std::string &id, const char *kind = "song") {
    Item i;
    i.kind = kind;
    i.id = id;
    i.title = "T " + id;
    i.artist = "Synth";
    i.album = "Tones";
    i.duration_s = 12;
    return i;
}

// MPREb_a: an album with a repeated song and an episode in it; VLPLx: a playlist; UCartist: not a list.
bool lists(const std::string &id, BrowsePage &out, std::string &err) {
    out = BrowsePage();
    if (id == "MPREb_a") {
        out.kind = "album";
        out.title = "Album A";
        out.subtitle = "Album • 1998";
        out.thumb = "http://t/a";
        out.items = {song("s1"), song("s2"), song("s1"), song("e1", "episode"), song("s3")};
    } else if (id == "VLPLx") {
        out.kind = "playlist";
        out.title = "Mix";
        out.artist = "Someone";   // no subtitle: the artist stands in
        out.items = g_flipped ? std::vector<Item>{song("s4"), song("s5")} : std::vector<Item>{song("s3"), song("s4")};
    } else if (id == "UCartist") {
        out.kind = "artist";
        out.items = {song("s1")};
    } else {
        err = "no such page (test)";
        return false;
    }
    return true;
}

size_t opened() {
    std::lock_guard<std::mutex> lk(g_opened_mu);
    return g_opened.size();
}

// A started engine on `dir`, run on a thread of its own. Every source takes 2 s per segment.
struct Running {
    std::unique_ptr<Engine> e;
    std::thread t;
    explicit Running(const std::string &dir = g_dir) {
        EngineOptions o;
        o.data_dir = dir;
        o.version = "test";
        o.sinks = [] { return std::make_unique<NullSink>(true); };
        o.lists = lists;
        o.sources = [](const Track &t, std::string &err) -> std::unique_ptr<Source> {
            {
                std::lock_guard<std::mutex> lk(g_opened_mu);
                g_opened.push_back(t.id);
            }
            ptest::FileSource::Options so;
            so.delay_ms = 2000;
            so.loops = 5;
            auto s = std::make_unique<ptest::FileSource>(ptest::fixture("tone440_12s.webm"), so);
            if (!s->open(err)) return nullptr;
            return s;
        };
        e = std::make_unique<Engine>(std::move(o));
        std::string err;
        CHECK(e->start(err));
        t = std::thread([this] { e->run(); });
    }
    ~Running() {
        e->stop();
        if (t.joinable()) t.join();
    }
};

std::string song_json(const std::string &id, const char *kind = "song") {
    return "{\"kind\":\"" + std::string(kind) + "\",\"id\":\"" + id + "\",\"title\":\"T " + id +
           "\",\"artist\":\"Synth\",\"thumb\":\"http://t/" + id + "\",\"duration_s\":12}";
}

std::string ids(Json items) {
    std::string s;
    for (Json i : items.items()) s += i["id"].string() + ",";
    return s;
}

}  // namespace

int main() {
    char tmpl[] = "/tmp/bbm_dl_engine_XXXXXX";
    g_dir = mkdtemp(tmpl);
    JsonDoc d;
    const auto t0 = std::chrono::steady_clock::now();

    {
        Running r;
        Client c(r.e->port());
        CHECK(c.hello(r.e->token()));
        CHECK(parse(c.cmd("downloads"), d)["result"]["items"].size() == 0);
        Json q = parse(c.cmd("download", "\"id\":\"MPREb_a\""), d)["result"];
        CHECK(!q["on"].boolean());
        CHECK_EQ(q["total"].i64(), 0);
        CHECK_EQ(parse(c.cmd("download_tracks", "\"id\":\"MPREb_a\""), d)["error"]["code"].string(), "not_found");

        // an album: the repeat and the episode are dropped
        Json a = parse(c.cmd("download", "\"id\":\"MPREb_a\",\"on\":true"), d)["result"];
        CHECK_EQ(a["id"].string(), "MPREb_a");
        CHECK(a["on"].boolean());
        CHECK_EQ(a["total"].i64(), 3);
        CHECK_EQ(a["offline"].i64(), 0);
        CHECK(c.wait_event([](Json e) { return is_ev(e, "download") && e["id"].string() == "MPREb_a" && e["on"].boolean() && e["total"].i64() == 3; }, 5000) >= 0);
        Json q2 = parse(c.cmd("download", "\"id\":\"MPREb_a\""), d)["result"];
        CHECK(q2["on"].boolean());
        CHECK_EQ(q2["total"].i64(), 3);

        // a playlist: PLx and VLPLx are the same download
        Json p = parse(c.cmd("download", "\"id\":\"PLx\",\"on\":true"), d)["result"];
        CHECK_EQ(p["id"].string(), "VLPLx");
        CHECK_EQ(p["total"].i64(), 2);
        CHECK(parse(c.cmd("download", "\"id\":\"VLPLx\""), d)["result"]["on"].boolean());
        CHECK(parse(c.cmd("download", "\"id\":\"PLx\""), d)["result"]["on"].boolean());

        Json l = parse(c.cmd("downloads"), d)["result"]["items"];
        CHECK_EQ(l.size(), size_t(2));
        CHECK_EQ(ids(l), "VLPLx,MPREb_a,");
        CHECK_EQ(l[0]["kind"].string(), "playlist");
        CHECK_EQ(l[0]["title"].string(), "Mix");
        CHECK_EQ(l[0]["subtitle"].string(), "Someone");
        CHECK_EQ(l[1]["kind"].string(), "album");
        CHECK_EQ(l[1]["subtitle"].string(), "Album • 1998");
        CHECK_EQ(l[1]["thumb"].string(), "http://t/a");
        CHECK(l[1]["added_at"].i64() > 0);
        CHECK_EQ(l[1]["total"].i64(), 3);
        CHECK_EQ(l[1]["offline"].i64(), 0);

        Json tr = parse(c.cmd("download_tracks", "\"id\":\"MPREb_a\""), d)["result"]["items"];
        CHECK_EQ(ids(tr), "s1,s2,s3,");
        CHECK_EQ(tr[0]["title"].string(), "T s1");
        CHECK_EQ(tr[0]["kind"].string(), "song");
        CHECK(tr[0]["offline"].is_bool());
        CHECK(!tr[0]["offline"].boolean());
        CHECK_EQ(ids(parse(c.cmd("download_tracks", "\"id\":\"PLx\""), d)["result"]["items"]), "s3,s4,");

        // a refresh reads the list again and replaces it
        g_flipped = true;
        const size_t mark = c.events.size();
        Json rf = parse(c.cmd("download", "\"id\":\"VLPLx\",\"on\":true"), d)["result"];
        CHECK_EQ(rf["total"].i64(), 2);
        CHECK(c.wait_event([](Json e) { return is_ev(e, "download") && e["id"].string() == "VLPLx"; }, 5000, mark) >= 0);
        CHECK_EQ(ids(parse(c.cmd("download_tracks", "\"id\":\"VLPLx\""), d)["result"]["items"]), "s4,s5,");
        l = parse(c.cmd("downloads"), d)["result"]["items"];
        CHECK_EQ(l.size(), size_t(2));
        CHECK_EQ(ids(l), "VLPLx,MPREb_a,");   // still newest first: the refresh keeps its date

        // not a list, not there, not a request
        CHECK_EQ(parse(c.cmd("download", "\"id\":\"UCartist\",\"on\":true"), d)["error"]["code"].string(), "bad_request");
        CHECK_EQ(parse(c.cmd("download", "\"id\":\"nope\",\"on\":true"), d)["error"]["code"].string(), "network");
        CHECK(!parse(c.cmd("download", "\"id\":\"UCartist\""), d)["result"]["on"].boolean());
        CHECK_EQ(parse(c.cmd("download"), d)["error"]["code"].string(), "bad_request");
        CHECK_EQ(parse(c.cmd("download", "\"id\":3"), d)["error"]["code"].string(), "bad_request");
        CHECK_EQ(parse(c.cmd("download", "\"id\":\"MPREb_a\",\"on\":\"yes\""), d)["error"]["code"].string(), "bad_request");
        CHECK_EQ(parse(c.cmd("download_tracks"), d)["error"]["code"].string(), "bad_request");
    }

    {  // restarted on the same folder: the downloads are still there (and the downloader is cut short at the end)
        Running r;
        Client c(r.e->port());
        CHECK(c.hello(r.e->token()));
        CHECK_EQ(ids(parse(c.cmd("downloads"), d)["result"]["items"]), "VLPLx,MPREb_a,");
        CHECK_EQ(ids(parse(c.cmd("download_tracks", "\"id\":\"VLPLx\""), d)["result"]["items"]), "s4,s5,");
        Json q = parse(c.cmd("download", "\"id\":\"MPREb_a\""), d)["result"];
        CHECK(q["on"].boolean());
        CHECK_EQ(q["total"].i64(), 3);

        const size_t mark = c.events.size();
        Json off = parse(c.cmd("download", "\"id\":\"MPREb_a\",\"on\":false"), d)["result"];
        CHECK(!off["on"].boolean());
        CHECK_EQ(off["total"].i64(), 0);
        CHECK(c.wait_event([](Json e) { return is_ev(e, "download") && e["id"].string() == "MPREb_a" && !e["on"].boolean(); }, 5000, mark) >= 0);
        CHECK(!parse(c.cmd("download", "\"id\":\"MPREb_a\""), d)["result"]["on"].boolean());
        CHECK_EQ(ids(parse(c.cmd("downloads"), d)["result"]["items"]), "VLPLx,");
        CHECK_EQ(parse(c.cmd("download_tracks", "\"id\":\"MPREb_a\""), d)["error"]["code"].string(), "not_found");

        // removing what is not there succeeds
        CHECK(parse(c.cmd("download", "\"id\":\"MPREb_a\",\"on\":false"), d)["ok"].boolean());
        CHECK(parse(c.cmd("download", "\"id\":\"MPREb_a\",\"on\":true"), d)["ok"].boolean());   // queued again: the downloader is in a 2 s read
    }

    {
        Running r;
        Client c(r.e->port());
        CHECK(c.hello(r.e->token()));
        CHECK_EQ(ids(parse(c.cmd("downloads"), d)["result"]["items"]), "MPREb_a,VLPLx,");
    }
    {  // one song, video or episode is a download of its own
        Running r;
        Client c(r.e->port());
        CHECK(c.hello(r.e->token()));
        CHECK_EQ(parse(c.cmd("offline"), d)["result"]["ids"].size(), size_t(0));   // nothing is whole in this test
        CHECK_EQ(parse(c.cmd("offline"), d)["result"]["own"].size(), size_t(0));   // present, and empty for the same reason

        Json a = parse(c.cmd("download", "\"item\":" + song_json("s9") + ",\"on\":true"), d)["result"];
        CHECK_EQ(a["id"].string(), "s9");
        CHECK(a["on"].boolean());
        CHECK_EQ(a["total"].i64(), 1);
        CHECK_EQ(a["offline"].i64(), 0);
        CHECK(c.wait_event([](Json e) { return is_ev(e, "download") && e["id"].string() == "s9" && e["on"].boolean(); }, 5000) >= 0);
        CHECK(parse(c.cmd("download", "\"id\":\"s9\""), d)["result"]["on"].boolean());
        CHECK(parse(c.cmd("download", "\"item\":" + song_json("s9")), d)["result"]["on"].boolean());   // a question
        Json l = parse(c.cmd("downloads"), d)["result"]["items"];
        Json mine;
        for (Json i : l.items())
            if (i["id"].string() == "s9") mine = i;
        CHECK_EQ(mine["kind"].string(), "song");
        CHECK_EQ(mine["title"].string(), "T s9");
        CHECK_EQ(mine["subtitle"].string(), "Synth");
        CHECK_EQ(mine["thumb"].string(), "http://t/s9");
        CHECK_EQ(mine["total"].i64(), 1);
        Json tr = parse(c.cmd("download_tracks", "\"id\":\"s9\""), d)["result"]["items"];
        CHECK_EQ(ids(tr), "s9,");
        CHECK_EQ(tr[0]["title"].string(), "T s9");
        // sent again, it replaces the first
        CHECK(parse(c.cmd("download", "\"item\":" + song_json("s9", "video") + ",\"on\":true"), d)["result"]["on"].boolean());
        size_t n9 = 0;
        for (Json i : parse(c.cmd("downloads"), d)["result"]["items"].items()) n9 += i["id"].string() == "s9" ? 1 : 0;
        CHECK_EQ(n9, size_t(1));

        // a video id can start with "PL": the raw id is looked up first
        Json v = parse(c.cmd("download", "\"item\":" + song_json("PLvid1", "video") + ",\"on\":true"), d)["result"];
        CHECK_EQ(v["id"].string(), "PLvid1");
        CHECK_EQ(v["total"].i64(), 1);
        CHECK(parse(c.cmd("download", "\"id\":\"PLvid1\""), d)["result"]["on"].boolean());
        CHECK_EQ(ids(parse(c.cmd("download_tracks", "\"id\":\"PLvid1\""), d)["result"]["items"]), "PLvid1,");
        CHECK(!parse(c.cmd("download", "\"id\":\"PLvid1\",\"on\":false"), d)["result"]["on"].boolean());
        Json gone = parse(c.cmd("download", "\"id\":\"PLvid1\""), d)["result"];
        CHECK(!gone["on"].boolean());
        CHECK_EQ(gone["id"].string(), "VLPLvid1");   // not downloaded: asked for as a playlist

        // not a song
        CHECK_EQ(parse(c.cmd("download", "\"item\":" + song_json("MPREb_1", "album") + ",\"on\":true"), d)["error"]["code"].string(), "bad_request");
        CHECK_EQ(parse(c.cmd("download", "\"item\":\"x\",\"on\":true"), d)["error"]["code"].string(), "bad_request");

        CHECK(!parse(c.cmd("download", "\"id\":\"s9\",\"on\":false"), d)["result"]["on"].boolean());
        CHECK_EQ(parse(c.cmd("download_tracks", "\"id\":\"s9\""), d)["error"]["code"].string(), "not_found");
        CHECK_EQ(parse(c.cmd("offline"), d)["result"]["ids"].size(), size_t(0));
    }

    {  // pause: nothing is fetched while it lasts, not even the song in flight, and it holds across a restart
        char tmpl2[] = "/tmp/bbm_dl_pause_XXXXXX";
        const std::string dir = mkdtemp(tmpl2);
        const auto fetched = [&](int ms) {   // sources opened during the next `ms`
            const size_t n = opened();
            std::this_thread::sleep_for(std::chrono::milliseconds(ms));
            return opened() - n;
        };
        {
            Running r(dir);
            Client c(r.e->port());
            CHECK(c.hello(r.e->token()));
            CHECK(!parse(c.cmd("download", "\"id\":\"MPREb_a\""), d)["result"]["paused"].boolean());
            CHECK(!parse(c.cmd("download", "\"id\":\"nope\""), d)["result"]["paused"].boolean());   // not there
            CHECK(parse(c.cmd("download", "\"id\":\"MPREb_a\",\"on\":true"), d)["ok"].boolean());   // s1 starts at once
            const size_t mark = c.events.size();
            Json p = parse(c.cmd("download", "\"id\":\"MPREb_a\",\"paused\":true"), d)["result"];
            CHECK(p["on"].boolean());
            CHECK(p["paused"].boolean());
            CHECK_EQ(p["total"].i64(), 3);
            CHECK(c.wait_event([](Json e) { return is_ev(e, "download") && e["id"].string() == "MPREb_a" && e["paused"].boolean(); }, 5000, mark) >= 0);
            CHECK(parse(c.cmd("download", "\"id\":\"MPREb_a\""), d)["result"]["paused"].boolean());
            Json l = parse(c.cmd("downloads"), d)["result"]["items"];
            CHECK_EQ(l.size(), size_t(1));
            CHECK(l[0]["paused"].boolean());

            // a refresh keeps it paused and queues nothing
            Json rf = parse(c.cmd("download", "\"id\":\"MPREb_a\",\"on\":true"), d)["result"];
            CHECK(rf["paused"].boolean());
            CHECK_EQ(rf["total"].i64(), 3);

            // the song in flight stops at its next segment (2 s), and no other one is started
            CHECK(fetched(3500) <= 1);
            CHECK_EQ(fetched(2500), size_t(0));

            // bad requests: not with on or item, not a boolean, nothing there
            CHECK_EQ(parse(c.cmd("download", "\"id\":\"MPREb_a\",\"paused\":false,\"on\":true"), d)["error"]["code"].string(), "bad_request");
            CHECK_EQ(parse(c.cmd("download", "\"item\":" + song_json("s9") + ",\"paused\":true"), d)["error"]["code"].string(), "bad_request");
            CHECK_EQ(parse(c.cmd("download", "\"id\":\"MPREb_a\",\"paused\":\"yes\""), d)["error"]["code"].string(), "bad_request");
            CHECK_EQ(parse(c.cmd("download", "\"paused\":true"), d)["error"]["code"].string(), "bad_request");
            CHECK_EQ(parse(c.cmd("download", "\"id\":\"nope\",\"paused\":true"), d)["error"]["code"].string(), "not_found");
            CHECK(parse(c.cmd("download", "\"id\":\"MPREb_a\""), d)["result"]["paused"].boolean());
        }
        {  // restarted: still paused, nothing fetched
            Running r(dir);
            Client c(r.e->port());
            CHECK(c.hello(r.e->token()));
            CHECK(parse(c.cmd("download", "\"id\":\"MPREb_a\""), d)["result"]["paused"].boolean());
            CHECK(parse(c.cmd("downloads"), d)["result"]["items"][0]["paused"].boolean());
            CHECK_EQ(fetched(2500), size_t(0));

            // resumed: the tracks are fetched again
            const size_t n = opened();
            const size_t mark = c.events.size();
            Json u = parse(c.cmd("download", "\"id\":\"MPREb_a\",\"paused\":false"), d)["result"];
            CHECK(u["on"].boolean());
            CHECK(!u["paused"].boolean());
            CHECK(c.wait_event([](Json e) { return is_ev(e, "download") && e["id"].string() == "MPREb_a" && !e["paused"].boolean(); }, 5000, mark) >= 0);
            for (int i = 0; i < 50 && opened() == n; i++) std::this_thread::sleep_for(std::chrono::milliseconds(100));
            CHECK(opened() > n);
            CHECK(!parse(c.cmd("downloads"), d)["result"]["items"][0]["paused"].boolean());

            // removing a paused one forgets the pause
            CHECK(parse(c.cmd("download", "\"id\":\"MPREb_a\",\"paused\":true"), d)["result"]["paused"].boolean());
            CHECK(!parse(c.cmd("download", "\"id\":\"MPREb_a\",\"on\":false"), d)["result"]["paused"].boolean());
            CHECK_EQ(parse(c.cmd("download", "\"id\":\"MPREb_a\",\"paused\":false"), d)["error"]["code"].string(), "not_found");
        }
    }
    CHECK(etest::ms_since(t0) < 40000);
    return check_done();
}
