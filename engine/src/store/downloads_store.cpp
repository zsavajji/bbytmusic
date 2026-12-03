#include "store/downloads_store.h"

namespace bbm {
namespace {

bool step_done(Stmt &s, std::string &err) {
    if (s.step() != Step::Done) {
        err = s.error();
        return false;
    }
    return true;
}

// One statement with one text parameter, run to its end.
bool run_one(Db &db, const char *sql, const std::string &arg, std::string &err) {
    Stmt s;
    if (!s.prepare(db, sql, err)) return false;
    s.bind(1, arg);
    return step_done(s, err);
}

}  // namespace

bool put_download(Db &db, const DownloadRow &d, const std::vector<TrackRow> &tracks, const std::set<std::string> &offline_ids,
                  std::string &err) {
    std::lock_guard<std::recursive_mutex> lk(db.mu());
    Tx tx(db);  // rolls back on any early return
    if (!tx.begin(err)) return false;
    for (const TrackRow &t : tracks)
        if (!upsert_track(db, t, err)) return false;
    int64_t added_at = d.added_at;
    int64_t paused = d.paused ? 1 : 0;
    {
        Stmt s;   // INSERT OR REPLACE below would lose them: read the first date and the pause back
        if (!s.prepare(db, "SELECT added_at,paused FROM downloads WHERE id=?", err)) return false;
        s.bind(1, d.id);
        const Step r = s.step();
        if (r == Step::Error) {
            err = s.error();
            return false;
        }
        if (r == Step::Row) {
            added_at = s.i64(0);
            paused = s.i64(1);
        }
    }
    {
        Stmt s;
        if (!s.prepare(db, "INSERT OR REPLACE INTO downloads(id,kind,title,subtitle,thumb,added_at,paused) VALUES(?,?,?,?,?,?,?)", err)) return false;
        s.bind(1, d.id);
        s.bind(2, d.kind);
        s.bind(3, d.title);
        s.bind(4, d.subtitle);
        s.bind(5, d.thumb);
        s.bind(6, added_at);
        s.bind(7, paused);
        if (!step_done(s, err)) return false;
    }
    if (!run_one(db, "DELETE FROM download_tracks WHERE download_id=?", d.id, err)) return false;
    Stmt s;
    if (!s.prepare(db, "INSERT INTO download_tracks(download_id,position,track_id,offline) VALUES(?,?,?,?)", err)) return false;
    int64_t pos = 0;
    for (const TrackRow &t : tracks) {
        s.reset();
        s.bind(1, d.id);
        s.bind(2, pos++);
        s.bind(3, t.id);
        s.bind(4, int64_t(offline_ids.count(t.id) ? 1 : 0));
        if (!step_done(s, err)) return false;
    }
    return tx.commit(err);
}

bool remove_download(Db &db, const std::string &id, std::string &err) {
    std::lock_guard<std::recursive_mutex> lk(db.mu());
    Tx tx(db);
    if (!tx.begin(err) || !run_one(db, "DELETE FROM download_tracks WHERE download_id=?", id, err) ||
        !run_one(db, "DELETE FROM downloads WHERE id=?", id, err))
        return false;
    return tx.commit(err);
}

bool list_downloads(Db &db, std::vector<DownloadRow> &out, std::string &err) {
    std::lock_guard<std::recursive_mutex> lk(db.mu());
    out.clear();
    Stmt s;
    if (!s.prepare(db,
                   "SELECT d.id,d.kind,d.title,d.subtitle,d.thumb,d.added_at,"
                   "(SELECT COUNT(*) FROM download_tracks x WHERE x.download_id=d.id),"
                   "(SELECT COUNT(*) FROM download_tracks x WHERE x.download_id=d.id AND x.offline=1),d.paused "
                   "FROM downloads d ORDER BY d.added_at DESC,d.rowid DESC",
                   err))
        return false;
    Step r;
    while ((r = s.step()) == Step::Row) {
        DownloadRow d;
        d.id = s.text(0);
        d.kind = s.text(1);
        d.title = s.text(2);
        d.subtitle = s.text(3);
        d.thumb = s.text(4);
        d.added_at = s.i64(5);
        d.total = int(s.i64(6));
        d.offline = int(s.i64(7));
        d.paused = s.i64(8) != 0;
        out.push_back(std::move(d));
    }
    if (r == Step::Error) {
        err = s.error();
        return false;
    }
    return true;
}

bool list_download_tracks(Db &db, const std::string &id, std::vector<std::pair<TrackRow, bool>> &out, std::string &err) {
    std::lock_guard<std::recursive_mutex> lk(db.mu());
    out.clear();
    Stmt s;
    if (!s.prepare(db,
                   (std::string("SELECT ") + kTrackColumns +
                    ",x.offline FROM download_tracks x JOIN tracks t ON t.id=x.track_id WHERE x.download_id=? ORDER BY x.position")
                       .c_str(),
                   err))
        return false;
    s.bind(1, id);
    Step r;
    while ((r = s.step()) == Step::Row) out.emplace_back(read_track(s, 0), s.i64(8) != 0);
    if (r == Step::Error) {
        err = s.error();
        return false;
    }
    return true;
}

bool all_download_tracks(Db &db, std::vector<std::pair<std::string, std::string>> &out, std::set<std::string> &offline_ids,
                         std::string &err) {
    std::lock_guard<std::recursive_mutex> lk(db.mu());
    out.clear();
    offline_ids.clear();
    Stmt s;
    if (!s.prepare(db, "SELECT download_id,track_id,offline FROM download_tracks ORDER BY download_id,position", err)) return false;
    Step r;
    while ((r = s.step()) == Step::Row) {
        out.emplace_back(s.text(0), s.text(1));
        if (s.i64(2) != 0) offline_ids.insert(s.text(1));
    }
    if (r == Step::Error) {
        err = s.error();
        return false;
    }
    return true;
}

bool set_download_paused(Db &db, const std::string &id, bool paused, std::string &err) {
    std::lock_guard<std::recursive_mutex> lk(db.mu());
    Stmt s;
    if (!s.prepare(db, "UPDATE downloads SET paused=? WHERE id=?", err)) return false;
    s.bind(1, int64_t(paused ? 1 : 0));
    s.bind(2, id);
    return step_done(s, err);
}

bool paused_downloads(Db &db, std::set<std::string> &out, std::string &err) {
    std::lock_guard<std::recursive_mutex> lk(db.mu());
    out.clear();
    Stmt s;
    if (!s.prepare(db, "SELECT id FROM downloads WHERE paused=1", err)) return false;
    Step r;
    while ((r = s.step()) == Step::Row) out.insert(s.text(0));
    if (r == Step::Error) {
        err = s.error();
        return false;
    }
    return true;
}

bool set_track_offline(Db &db, const std::string &track_id, std::string &err) {
    std::lock_guard<std::recursive_mutex> lk(db.mu());
    return run_one(db, "UPDATE download_tracks SET offline=1 WHERE track_id=?", track_id, err);
}

}  // namespace bbm
