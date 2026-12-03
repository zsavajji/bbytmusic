// `save` through a real Engine and its socket, with no network: the lists come from a fake reader and
// the AAC from the fixture (tests/fixtures/media/sine_frag_2s.m4a, see media/m4a_tags_test.cpp); the
// items have no cover, so none is fetched.
#include <sys/stat.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <memory>
#include <thread>

#include "audio/null_sink.h"
#include "check.h"
#include "engine/client.h"
#include "engine/engine.h"
#include "m4a_reader.h"

using namespace bbm;
using etest::Client;
using etest::is_ev;
using etest::parse;

namespace {

std::string g_dir;
std::atomic<int> g_fetches{0};
// The test seam of the stop tests: a track whose id starts with "w" waits in the fake AAC while g_open is
// false, and counts itself in g_entered once it has started.
std::atomic<bool> g_open{true};
std::atomic<int> g_entered{0};

std::vector<uint8_t> read_file(const std::string &p) {
    std::ifstream f(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

bool exists(const std::string &p) {
    struct stat st;
    return ::stat(p.c_str(), &st) == 0;
}

Item song(const std::string &id, const std::string &title = "") {
    Item i;
    i.kind = "song";
    i.id = id;
    i.title = title.empty() ? "T " + id : title;
    i.artist = "Synth";
    i.album = "Tones";
    i.duration_s = 2;
    return i;
}

// MPREb_a: an album of three, one with a name a file cannot have; VLPLx: a playlist with a track that fails.
bool lists(const std::string &id, BrowsePage &out, std::string &err) {
    out = BrowsePage();
    if (id == "MPREb_a") {
        out.kind = "album";
        out.title = "Album: A";
        out.subtitle = "Album • 1998";   // not the artist
        out.items = {song("s1"), song("s2"), song("x1", " AC/DC: Live? ")};
    } else if (id == "MPREb_b") {   // never downloaded: saved straight from the list
        out.kind = "album";
        out.title = "B";
        out.artist = "Band";
        out.items = {song("s5"), song("s6")};
    } else if (id == "MPREb_c") {   // four tracks that wait for the test
        out.kind = "album";
        out.title = "C";
        out.artist = "Band";
        out.items = {song("w1"), song("w2"), song("w3"), song("w4")};
    } else if (id == "VLPLx") {
        out.kind = "playlist";
        out.title = "Mix";
        out.items = {song("s3"), song("bad")};
    } else {
        err = "no such page (test)";
        return false;
    }
    return true;
}

struct Running {
    std::unique_ptr<Engine> e;
    std::thread t;
    Running() {
        EngineOptions o;
        o.data_dir = g_dir;
        o.music_dir = g_dir + "/music";
        o.version = "test";
        o.sinks = [] { return std::make_unique<NullSink>(true); };
        o.lists = lists;
        o.sources = [](const Track &, std::string &err) -> std::unique_ptr<Source> {
            err = "no source (test)";
            return nullptr;
        };
        o.aac = [](const std::string &id, std::vector<uint8_t> &file, int64_t &ms, std::string &err) {
            g_fetches++;
            if (id[0] == 'w') {
                g_entered++;
                while (!g_open) std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
            if (id == "bad") {
                err = "unavailable (test)";
                return false;
            }
            file = read_file(std::string(BBM_FIXTURES) + "/media/sine_frag_2s.m4a");
            ms = 2000;
            return true;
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

// The save event that ends the save `id` (done + failed == total), from `mark` on; null if none came.
Json finished(Client &c, JsonDoc &d, const std::string &id, size_t mark) {
    const int at = c.wait_event([&](Json e) {
        return is_ev(e, "save") && e["id"].string() == id && e["done"].i64() + e["failed"].i64() == e["total"].i64();
    }, 10000, mark);
    if (at < 0) return Json();
    return parse(c.events[size_t(at)], d);
}

// Waits (up to 10 s) until `n` blocked tracks have started.
bool entered(int n) {
    for (int i = 0; i < 10000 && g_entered < n; i++) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    return g_entered >= n;
}

// `saved` for `args`: {saved, total}, or {-1, -1} when it was refused.
std::pair<int64_t, int64_t> saved(Client &c, JsonDoc &d, const std::string &args) {
    Json r = parse(c.cmd("saved", args), d)["result"];
    if (r.is_null()) return {-1, -1};
    return {r["saved"].i64(), r["total"].i64()};
}

}  // namespace

int main() {
    char tmpl[] = "/tmp/bbm_save_engine_XXXXXX";
    g_dir = mkdtemp(tmpl);
    const std::string album = g_dir + "/music/BBMusic/Synth/Album_ A/";
    JsonDoc d, de;
    Running r;
    Client c(r.e->port());
    CHECK(c.hello(r.e->token()));
    CHECK(parse(c.cmd("download", "\"id\":\"MPREb_a\",\"on\":true"), d)["ok"].boolean());
    CHECK(parse(c.cmd("download", "\"id\":\"VLPLx\",\"on\":true"), d)["ok"].boolean());

    {  // an album: numbered, under its own title and its tracks' artist; asked twice, queued once
        CHECK(saved(c, d, "\"id\":\"MPREb_a\"") == std::make_pair(int64_t(0), int64_t(3)));   // nothing there yet
        CHECK_EQ(parse(c.cmd("saved", "\"id\":\"MPREb_a\""), d)["result"]["id"].string(), "MPREb_a");
        size_t mark = c.events.size();
        Json a = parse(c.cmd("save", "\"id\":\"MPREb_a\""), d)["result"];
        CHECK_EQ(a["id"].string(), "MPREb_a");
        CHECK_EQ(a["total"].i64(), 3);
        CHECK_EQ(parse(c.cmd("save", "\"id\":\"MPREb_a\""), d)["result"]["total"].i64(), 3);
        Json e = finished(c, de, "MPREb_a", mark);
        CHECK(!e.is_null());
        CHECK_EQ(e["done"].i64(), 3);
        CHECK_EQ(e["failed"].i64(), 0);
        CHECK_EQ(e["file"].string(), album + "03 AC_DC_ Live_.m4a");
        int counted = 0;   // one event per track, counting up
        for (size_t i = mark; i < c.events.size(); i++)
            if (Json v = parse(c.events[i], de); is_ev(v, "save") && v["id"].string() == "MPREb_a") CHECK_EQ(v["done"].i64(), ++counted);
        CHECK_EQ(counted, 3);
        CHECK_EQ(g_fetches.load(), 3);
        CHECK(exists(album + "01 T s1.m4a"));
        CHECK(exists(album + "02 T s2.m4a"));
        CHECK(!exists(album + ".02 T s2.m4a.part"));
        struct stat st;
        CHECK(::stat((album + "02 T s2.m4a").c_str(), &st) == 0 && (st.st_mode & 0777) == 0664);

        const std::vector<uint8_t> f = read_file(album + "02 T s2.m4a");
        CHECK(f.size() > 8 && std::string(f.begin() + 4, f.begin() + 8) == "ftyp");
        CHECK_EQ(m4a_test::tag(f, "\xA9nam"), std::string("T s2"));
        CHECK_EQ(m4a_test::tag(f, "\xA9" "ART"), std::string("Synth"));
        CHECK_EQ(m4a_test::tag(f, "\xA9" "alb"), std::string("Album: A"));
        CHECK_EQ(m4a_test::tag(f, "aART"), std::string("Synth"));
        CHECK_EQ(m4a_test::tag(f, "trkn"), std::string("\0\0\0\2\0\3\0\0", 8));
        CHECK_EQ(m4a_test::tag(f, "covr"), std::string());
        CHECK_EQ(m4a_test::duration(f, {"moov", "trak", "mdia", "mdhd"}, 12, 20), uint64_t(88200));

        // again: every file is there, so nothing is fetched
        mark = c.events.size();
        CHECK_EQ(parse(c.cmd("save", "\"id\":\"MPREb_a\""), d)["result"]["total"].i64(), 3);
        e = finished(c, de, "MPREb_a", mark);
        CHECK(!e.is_null());
        CHECK_EQ(e["done"].i64(), 3);
        CHECK_EQ(g_fetches.load(), 3);

        // `saved` counts the files: all, then one fewer once one is deleted
        CHECK(saved(c, d, "\"id\":\"MPREb_a\"") == std::make_pair(int64_t(3), int64_t(3)));
        CHECK_EQ(std::remove((album + "01 T s1.m4a").c_str()), 0);
        CHECK(saved(c, d, "\"id\":\"MPREb_a\"") == std::make_pair(int64_t(2), int64_t(3)));
    }
    {  // a playlist: in its own folder, numbered, an album of Various Artists; a failure is counted
        const size_t mark = c.events.size();
        CHECK_EQ(parse(c.cmd("save", "\"id\":\"PLx\""), d)["result"]["id"].string(), "VLPLx");
        Json e = finished(c, de, "VLPLx", mark);
        CHECK(!e.is_null());
        CHECK_EQ(e["done"].i64(), 1);
        CHECK_EQ(e["failed"].i64(), 1);
        CHECK(e["file"].is_null());
        const std::string p = g_dir + "/music/BBMusic/Mix/01 T s3.m4a";
        CHECK(exists(p));
        CHECK(saved(c, d, "\"id\":\"PLx\"") == std::make_pair(int64_t(1), int64_t(2)));   // the failed one is not there
        const std::vector<uint8_t> f = read_file(p);
        CHECK_EQ(m4a_test::tag(f, "\xA9" "alb"), std::string("Mix"));
        CHECK_EQ(m4a_test::tag(f, "\xA9" "ART"), std::string("Synth"));
        CHECK_EQ(m4a_test::tag(f, "aART"), std::string("Various Artists"));
        CHECK_EQ(m4a_test::tag(f, "trkn"), std::string("\0\0\0\1\0\2\0\0", 8));
    }
    {  // one item, no download needed: no album, so Singles
        const std::string s9 = "\"item\":{\"kind\":\"song\",\"id\":\"s9\",\"title\":\"T s9\",\"artist\":\"Synth\"}";
        CHECK(saved(c, d, s9) == std::make_pair(int64_t(0), int64_t(1)));
        const size_t mark = c.events.size();
        Json a = parse(c.cmd("save", s9), d)["result"];
        CHECK_EQ(a["id"].string(), "s9");
        CHECK_EQ(a["total"].i64(), 1);
        Json e = finished(c, de, "s9", mark);
        CHECK(!e.is_null());
        const std::string p = g_dir + "/music/BBMusic/Synth/Singles/T s9.m4a";
        CHECK_EQ(e["file"].string(), p);
        CHECK_EQ(m4a_test::tag(read_file(p), "\xA9" "alb"), std::string("Singles"));
        CHECK(saved(c, d, s9) == std::make_pair(int64_t(1), int64_t(1)));
    }
    {  // an album not downloaded: read as `download` reads it, under the page's artist
        CHECK(saved(c, d, "\"id\":\"MPREb_b\"") == std::make_pair(int64_t(0), int64_t(2)));   // read over the network
        const size_t mark = c.events.size();
        CHECK_EQ(parse(c.cmd("save", "\"id\":\"MPREb_b\""), d)["result"]["total"].i64(), 2);
        Json e = finished(c, de, "MPREb_b", mark);
        CHECK(!e.is_null());
        CHECK_EQ(e["done"].i64(), 2);
        CHECK(exists(g_dir + "/music/BBMusic/Band/B/01 T s5.m4a"));
        CHECK(exists(g_dir + "/music/BBMusic/Band/B/02 T s6.m4a"));
        CHECK(saved(c, d, "\"id\":\"MPREb_b\"") == std::make_pair(int64_t(2), int64_t(2)));
    }
    {  // stop: the queued tracks go, the one in flight ends it; `saves` lists what is saving
        CHECK_EQ(parse(c.cmd("saves"), d)["result"]["items"].size(), size_t(0));
        g_open = false;
        g_entered = 0;
        size_t mark = c.events.size();
        CHECK_EQ(parse(c.cmd("save", "\"id\":\"MPREb_c\""), d)["result"]["total"].i64(), 4);
        CHECK(entered(1));   // w1 is in flight, w2..w4 queued
        Json l = parse(c.cmd("saves"), d)["result"]["items"];
        CHECK_EQ(l.size(), size_t(1));
        CHECK_EQ(l[size_t(0)]["id"].string(), "MPREb_c");
        CHECK_EQ(l[size_t(0)]["total"].i64(), 4);
        CHECK_EQ(l[size_t(0)]["done"].i64(), 0);
        CHECK_EQ(l[size_t(0)]["title"].string(), "C");   // the list's title
        Json s1 = parse(c.cmd("save", "\"id\":\"MPREb_c\",\"stop\":true"), d)["result"];
        CHECK_EQ(s1["id"].string(), "MPREb_c");
        CHECK(s1["stopped"].boolean());
        g_open = true;
        Json e = finished(c, de, "MPREb_c", mark);
        CHECK(!e.is_null());
        CHECK(e["stopped"].boolean());
        CHECK_EQ(e["done"].i64() + e["failed"].i64(), e["total"].i64());
        CHECK_EQ(e["total"].i64(), 1);
        CHECK_EQ(e["title"].string(), "C");
        CHECK_EQ(g_entered.load(), 1);   // w2..w4 were never fetched
        CHECK_EQ(parse(c.cmd("saves"), d)["result"]["items"].size(), size_t(0));
        CHECK(!parse(c.cmd("save", "\"id\":\"MPREb_c\",\"stop\":true"), d)["result"]["stopped"].boolean());   // nothing saves now

        // a save queued behind a running one, stopped before it starts: the end comes at once, with nothing done
        g_open = false;
        g_entered = 0;
        mark = c.events.size();
        const std::string w9 = "\"item\":{\"kind\":\"song\",\"id\":\"w9\",\"title\":\"T w9\",\"artist\":\"Synth\"}";
        CHECK_EQ(parse(c.cmd("save", w9), d)["result"]["total"].i64(), 1);
        CHECK(entered(1));
        CHECK_EQ(parse(c.cmd("save", "\"id\":\"MPREb_b\""), d)["result"]["total"].i64(), 2);
        CHECK_EQ(parse(c.cmd("saves"), d)["result"]["items"].size(), size_t(2));
        CHECK(parse(c.cmd("save", "\"id\":\"MPREb_b\",\"stop\":true"), d)["result"]["stopped"].boolean());
        e = finished(c, de, "MPREb_b", mark);
        CHECK(!e.is_null());
        CHECK(e["stopped"].boolean());
        CHECK_EQ(e["total"].i64(), 0);
        CHECK_EQ(parse(c.cmd("saves"), d)["result"]["items"].size(), size_t(1));
        // the item form, the one in flight: it ends the save, stopped
        CHECK(parse(c.cmd("save", "\"stop\":true," + w9), d)["result"]["stopped"].boolean());
        g_open = true;
        e = finished(c, de, "w9", mark);
        CHECK(!e.is_null());
        CHECK(e["stopped"].boolean());
        CHECK_EQ(e["done"].i64(), 1);
        CHECK_EQ(e["title"].string(), "T w9");   // an item's own title
        CHECK_EQ(parse(c.cmd("saves"), d)["result"]["items"].size(), size_t(0));
    }
    {  // removing the download of a list stops its copy: the tracks queued are never fetched
        CHECK(parse(c.cmd("download", "\"id\":\"MPREb_c\",\"on\":true"), d)["ok"].boolean());
        g_open = false;
        g_entered = 0;
        const size_t mark = c.events.size();
        CHECK_EQ(parse(c.cmd("save", "\"id\":\"MPREb_c\""), d)["result"]["total"].i64(), 4);
        CHECK(entered(1));
        Json l = parse(c.cmd("saves"), d)["result"]["items"];
        CHECK_EQ(l.size(), size_t(1));
        CHECK_EQ(l[size_t(0)]["title"].string(), "C");   // from the stored download
        CHECK(parse(c.cmd("download", "\"id\":\"MPREb_c\",\"on\":false"), d)["ok"].boolean());
        g_open = true;
        Json e = finished(c, de, "MPREb_c", mark);
        CHECK(!e.is_null());
        CHECK(e["stopped"].boolean());
        CHECK_EQ(e["total"].i64(), 1);
        CHECK_EQ(g_entered.load(), 1);
        CHECK_EQ(parse(c.cmd("saves"), d)["result"]["items"].size(), size_t(0));
    }
    CHECK_EQ(parse(c.cmd("save", "\"id\":\"MPREb_a\",\"stop\":\"x\""), d)["error"]["code"].string(), "bad_request");
    CHECK_EQ(parse(c.cmd("save", "\"id\":\"MPREb_a\",\"stop\":false"), d)["error"]["code"].string(), "bad_request");
    // not there (the reader fails), not a request
    CHECK_EQ(parse(c.cmd("save", "\"id\":\"MPREb_none\""), d)["error"]["code"].string(), "network");
    CHECK_EQ(parse(c.cmd("save"), d)["error"]["code"].string(), "bad_request");
    CHECK_EQ(parse(c.cmd("save", "\"item\":{\"kind\":\"album\",\"id\":\"MPREb_1\"}"), d)["error"]["code"].string(), "bad_request");
    // `saved` refuses what `save` refuses
    CHECK_EQ(parse(c.cmd("saved"), d)["error"]["code"].string(), "bad_request");
    CHECK_EQ(parse(c.cmd("saved", "\"id\":\"\""), d)["error"]["code"].string(), "bad_request");
    CHECK_EQ(parse(c.cmd("saved", "\"item\":{\"kind\":\"album\",\"id\":\"MPREb_1\"}"), d)["error"]["code"].string(), "bad_request");
    CHECK_EQ(parse(c.cmd("saved", "\"id\":\"MPREb_none\""), d)["error"]["code"].string(), "network");
    return check_done();
}
