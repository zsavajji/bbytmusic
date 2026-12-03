#include <unistd.h>

#include <cstdlib>
#include <string>
#include <vector>

#include "check.h"
#include "store/downloads_store.h"
#include "store/schema.h"

using namespace bbm;

static TrackRow track(const std::string &id, const std::string &title) {
    return {id, title, "Artist " + id, "Album", "http://t/" + id, "UCa", "MPa", 200};
}

static DownloadRow download(const std::string &id, const std::string &title, int64_t at) {
    DownloadRow d;
    d.id = id;
    d.kind = "album";
    d.title = title;
    d.subtitle = "Album • 1998";
    d.thumb = "http://t/" + id;
    d.added_at = at;
    return d;
}

int main() {
    char tmpl[] = "/tmp/bbm_dl_XXXXXX";
    const std::string dir = mkdtemp(tmpl);
    std::string err;
    Db db;
    CHECK(open_store(db, dir + "/music.db", err));
    std::vector<DownloadRow> rows;
    CHECK(list_downloads(db, rows, err));
    CHECK(rows.empty());

    // put: two downloads sharing a track; the list is newest first, with its counts
    CHECK(put_download(db, download("MPREa", "First", 100), {track("a", "A"), track("b", "B"), track("c", "C")}, {"b"}, err));
    CHECK(put_download(db, download("VLPLx", "Second", 300), {track("c", "C"), track("d", "D")}, {}, err));
    CHECK(list_downloads(db, rows, err));
    CHECK_EQ(rows.size(), size_t(2));
    CHECK_EQ(rows[0].id, "VLPLx");
    CHECK_EQ(rows[0].total, 2);
    CHECK_EQ(rows[0].offline, 0);
    CHECK_EQ(rows[1].id, "MPREa");
    CHECK_EQ(rows[1].kind, "album");
    CHECK_EQ(rows[1].title, "First");
    CHECK_EQ(rows[1].subtitle, "Album • 1998");
    CHECK_EQ(rows[1].thumb, "http://t/MPREa");
    CHECK_EQ(rows[1].added_at, 100);
    CHECK_EQ(rows[1].total, 3);
    CHECK_EQ(rows[1].offline, 1);

    // the tracks come in position order, with their offline flag
    std::vector<std::pair<TrackRow, bool>> tr;
    CHECK(list_download_tracks(db, "MPREa", tr, err));
    CHECK_EQ(tr.size(), size_t(3));
    CHECK_EQ(tr[0].first.id, "a");
    CHECK_EQ(tr[1].first.id, "b");
    CHECK_EQ(tr[2].first.id, "c");
    CHECK_EQ(tr[2].first.duration_s, 200);
    CHECK(!tr[0].second);
    CHECK(tr[1].second);
    CHECK(list_download_tracks(db, "nobody", tr, err));
    CHECK(tr.empty());

    // put again: the tracks are replaced, added_at stays, the title is the new one
    CHECK(put_download(db, download("MPREa", "First 2", 999), {track("c", "C"), track("a", "A")}, {"a"}, err));
    CHECK(list_downloads(db, rows, err));
    CHECK_EQ(rows.size(), size_t(2));
    CHECK_EQ(rows[1].id, "MPREa");
    CHECK_EQ(rows[1].title, "First 2");
    CHECK_EQ(rows[1].added_at, 100);
    CHECK_EQ(rows[1].total, 2);
    CHECK_EQ(rows[1].offline, 1);
    CHECK(list_download_tracks(db, "MPREa", tr, err));
    CHECK_EQ(tr.size(), size_t(2));
    CHECK_EQ(tr[0].first.id, "c");
    CHECK_EQ(tr[1].first.id, "a");
    CHECK(tr[1].second);

    // set_track_offline marks it in every download that holds it
    CHECK(set_track_offline(db, "c", err));
    CHECK(list_downloads(db, rows, err));
    CHECK_EQ(rows[0].offline, 1);
    CHECK_EQ(rows[1].offline, 2);

    // start-up's view
    std::vector<std::pair<std::string, std::string>> all;
    std::set<std::string> off;
    CHECK(all_download_tracks(db, all, off, err));
    CHECK_EQ(all.size(), size_t(4));
    CHECK(off == (std::set<std::string>{"a", "c"}));

    // pause: stored, listed, and kept by a refresh (which cannot know about it)
    CHECK(!rows[0].paused);
    std::set<std::string> paused;
    CHECK(paused_downloads(db, paused, err));
    CHECK(paused.empty());
    CHECK(set_download_paused(db, "VLPLx", true, err));
    CHECK(set_download_paused(db, "nobody", true, err));   // not there: nothing happens
    CHECK(list_downloads(db, rows, err));
    CHECK_EQ(rows.size(), size_t(2));
    CHECK(rows[0].paused);
    CHECK(!rows[1].paused);
    CHECK(paused_downloads(db, paused, err));
    CHECK(paused == (std::set<std::string>{"VLPLx"}));
    CHECK(put_download(db, download("VLPLx", "Second 2", 5), {track("c", "C")}, {}, err));
    CHECK(list_downloads(db, rows, err));
    CHECK_EQ(rows[0].title, "Second 2");
    CHECK(rows[0].paused);
    CHECK_EQ(rows[0].total, 1);
    CHECK(set_download_paused(db, "VLPLx", false, err));
    CHECK(paused_downloads(db, paused, err));
    CHECK(paused.empty());
    CHECK(set_download_paused(db, "VLPLx", true, err));
    CHECK(set_track_offline(db, "c", err));   // a paused download still counts what is whole
    CHECK(list_downloads(db, rows, err));
    CHECK(rows[0].paused);

    // remove; removing what is not there is fine too, and the tracks' rows stay
    CHECK(remove_download(db, "VLPLx", err));
    CHECK(remove_download(db, "nobody", err));
    CHECK(list_downloads(db, rows, err));
    CHECK_EQ(rows.size(), size_t(1));
    CHECK_EQ(rows[0].id, "MPREa");
    CHECK(list_download_tracks(db, "VLPLx", tr, err));
    CHECK(tr.empty());
    CHECK(get_track(db, "d", err).has_value());

    {  // a database at version 3 gets the paused column, every download not paused
        Db raw;
        CHECK(raw.open(dir + "/v3.db", err));
        CHECK(raw.exec("CREATE TABLE downloads(id TEXT PRIMARY KEY, kind TEXT, title TEXT, subtitle TEXT, thumb TEXT, added_at INTEGER);"
                       "CREATE TABLE download_tracks(download_id TEXT NOT NULL, position INTEGER NOT NULL, track_id TEXT NOT NULL,"
                       " offline INTEGER NOT NULL DEFAULT 0, PRIMARY KEY(download_id, position));"
                       "INSERT INTO downloads VALUES('MPREold','album','Old','','',7);"
                       "PRAGMA user_version=3",
                       err));
        raw.close();
        Db old;
        CHECK(open_store(old, dir + "/v3.db", err));
        CHECK_EQ(old.user_version(), kSchemaVersion);
        CHECK(list_downloads(old, rows, err));
        CHECK_EQ(rows.size(), size_t(1));
        CHECK_EQ(rows[0].added_at, 7);
        CHECK(!rows[0].paused);
        CHECK(set_download_paused(old, "MPREold", true, err));
        CHECK(paused_downloads(old, paused, err));
        CHECK(paused == (std::set<std::string>{"MPREold"}));
    }
    return check_done();
}
