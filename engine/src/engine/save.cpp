// Engine: "Save to Music". A download's tracks, or one track, written as tagged .m4a files into the
// shared music folder, where the stock Music app plays them (it does not play .opus: the gate of
// docs/plan/downloads.md). The AAC is YouTube's itag 140, fetched again, whole; the cached Opus is not
// used. One saver thread, one track at a time; a file already there is kept, and none is ever deleted.
#include <sys/stat.h>

#include <cerrno>
#include <cstdio>
#include <algorithm>
#include <cstring>
#include <fstream>

#include "engine/engine.h"
#include "engine/item_json.h"
#include "innertube/browse.h"
#include "store/downloads_store.h"
#include "stream/resolve.h"
#include "util/log.h"

namespace bbm {
namespace {

constexpr int64_t kChunk = int64_t(1) << 20;   // one ranged GET: a single GET of the whole file is throttled
constexpr int64_t kMaxFile = int64_t(1) << 30;
constexpr int kCoverSize = 544;

Reply bad(std::string why) { return Reply::error("bad_request", std::move(why)); }

// A file or folder name: no /\:*?"<>| or control characters, no spaces or dots at either end, at most
// 100 bytes cut on a UTF-8 boundary; never empty.
std::string clean_name(const std::string &s) {
    std::string o;
    for (unsigned char c : s) o += c < 0x20 || c == 0x7f || std::strchr("/\\:*?\"<>|", c) ? '_' : char(c);
    auto trim = [](std::string &x) {
        const size_t a = x.find_first_not_of(" .");
        x = a == std::string::npos ? "" : x.substr(a, x.find_last_not_of(" .") - a + 1);
    };
    trim(o);
    if (o.size() > 100) {
        size_t n = 100;
        while (n > 0 && (uint8_t(o[n]) & 0xC0) == 0x80) n--;
        o.resize(n);
        trim(o);
    }
    return o.empty() ? "_" : o;
}

// The folders that are not there yet, 0775; an existing one is left as it is.
bool make_dirs(const std::string &path, std::string &err) {
    for (size_t i = 1; i <= path.size(); i++) {
        if (i < path.size() && path[i] != '/') continue;
        const std::string p = path.substr(0, i);
        struct stat st;
        if (::stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) continue;
        // The setgid parent gives the folder its group (1000_shared); no chmod, it could clear that bit.
        if (::mkdir(p.c_str(), 0775) != 0 && errno != EEXIST) {
            err = "mkdir " + p + ": " + std::strerror(errno);
            return false;
        }
    }
    return true;
}

// The track's itag 140 file, whole, in 1 MiB ranges with the client's User-Agent (as DashSource reads).
// refused: YouTube answered 403, and the next try gets another visitor id.
bool fetch_aac_once(Http &http, const std::string &id, const std::atomic<bool> *cancel, std::vector<uint8_t> &file,
                    int64_t &duration_ms, bool &refused, std::string &err) {
    refused = false;
    StreamInfo si;
    if (!resolve(id, si, err, Want::Aac)) return false;
    if (si.content_length <= 0 || si.content_length > kMaxFile) {
        err = "aac: a length of " + std::to_string(si.content_length);
        return false;
    }
    file.clear();
    file.reserve(size_t(si.content_length));
    for (int64_t first = 0; first < si.content_length; first += kChunk) {
        const int64_t last = std::min(first + kChunk, si.content_length) - 1;
        HttpRequest req;
        req.url = si.url;
        req.headers = {{"User-Agent", si.user_agent},
                       {"Range", "bytes=" + std::to_string(first) + "-" + std::to_string(last)},
                       {"Accept-Encoding", "identity"}};
        req.timeout_s = 60;
        req.cancel = cancel;
        const HttpResponse r = http.send(req);
        const std::string what = "aac: bytes " + std::to_string(first) + "-" + std::to_string(last) + ": ";
        if (!r.error.empty() || (r.status != 206 && r.status != 200) || int64_t(r.body.size()) != last - first + 1) {
            err = what + (!r.error.empty() ? r.error : "http " + std::to_string(r.status) + ", " + std::to_string(r.body.size()) + " bytes");
            refused = r.error.empty() && r.status == 403;
            if (refused) drop_visitor_data(si.visitor);
            return false;
        }
        file.insert(file.end(), r.body.begin(), r.body.end());
    }
    if (int64_t(file.size()) != si.content_length) {
        err = "aac: " + std::to_string(file.size()) + " bytes of " + std::to_string(si.content_length);
        return false;
    }
    duration_ms = si.duration_ms;
    return true;
}

bool fetch_aac(Http &http, const std::string &id, const std::atomic<bool> *cancel, std::vector<uint8_t> &file,
               int64_t &duration_ms, std::string &err) {
    bool refused = false;
    for (int tries = 1;; tries++) {
        err.clear();
        if (fetch_aac_once(http, id, cancel, file, duration_ms, refused, err)) return true;
        if (!refused || tries >= 4 || (cancel && *cancel)) return false;
        log_warn("save: " + id + ": " + err + "; again with another visitor id");
    }
}

// The cover as a JPEG, or nothing: a failure only loses the cover.
std::vector<uint8_t> fetch_cover(Http &http, const std::string &thumb, const std::atomic<bool> *cancel) {
    HttpRequest req;
    req.url = Thumbs::sized_url(thumb, kCoverSize);
    req.timeout_s = 15;
    req.cancel = cancel;
    const HttpResponse r = http.send(req);
    if (r.ok() && r.body.size() > 4 && uint8_t(r.body[0]) == 0xFF && uint8_t(r.body[1]) == 0xD8)
        return {r.body.begin(), r.body.end()};
    log_info("save: no cover from " + req.url + " (" + (r.error.empty() ? "http " + std::to_string(r.status) : r.error) + ")");
    return {};
}

// `album` and `album_artist` for a track of an album download (with its number of `of`), else "".
// A playlist's track (`playlist`: its title in `album`) goes into the playlist's own folder,
// BBMusic/<Playlist>/<NN> <Title>.m4a, tagged as an album of "Various Artists" so the Music app shows
// the playlist whole and in order (the user, 2026-12-03); its artist tag stays the track's.
SaveJob save_job(const std::string &dir, const std::string &save, const TrackRow &t, const std::string &album,
                         const std::string &album_artist, int number, int of, bool playlist = false) {
    SaveJob j;
    j.save = save;
    j.track = t.id;
    j.thumb = t.thumb;
    const std::string artist = !album_artist.empty() ? album_artist : !t.artist.empty() ? t.artist : "Unknown Artist";
    const std::string folder = !album.empty() ? album : !t.album.empty() ? t.album : "Singles";
    char nn[16] = "";
    if (number > 0) std::snprintf(nn, sizeof nn, "%02d ", number);
    j.path = playlist ? dir + "/BBMusic/" + clean_name(folder) + "/" + nn + clean_name(t.title) + ".m4a"
                      : dir + "/BBMusic/" + clean_name(artist) + "/" + clean_name(folder) + "/" + nn + clean_name(t.title) + ".m4a";
    j.tags.title = t.title;
    j.tags.artist = t.artist;
    j.tags.album = folder;
    j.tags.album_artist = album_artist;
    j.tags.track = number;
    j.tags.tracks = number > 0 ? of : 0;
    return j;
}

// The artist most of the tracks name (the first of a tie): an album's own artist is not stored, and
// its download's subtitle is "Album • 1998".
std::string album_artist(const std::vector<std::pair<TrackRow, bool>> &rows) {
    std::map<std::string, int> n;
    std::string best;
    for (const auto &[t, offline] : rows)
        if (!t.artist.empty() && ++n[t.artist] > n[best]) best = t.artist;
    return best;
}

// A `save` event's fields: the list's or song's title, the count so far, `file` when the track is there, `stopped` once it was stopped.
std::string save_event(const std::string &id, const std::string &title, int done, int failed, int total, bool stopped,
                       const std::string &file) {
    return "\"id\":" + json_quote(id) + ",\"title\":" + json_quote(title) + ",\"done\":" + std::to_string(done) + ",\"failed\":" + std::to_string(failed) +
           ",\"total\":" + std::to_string(total) + (file.empty() ? "" : ",\"file\":" + json_quote(file)) +
           (stopped ? ",\"stopped\":true" : "");
}

}  // namespace

// The files of a save as `save` and `saved` both ask for them: `item`'s one, or the tracks of `id`'s list (the
// stored one, else read as `download` reads it); `name` is the item's or the list's title. On false `fail` is the reply.
bool Engine::save_jobs(Json req, std::string &id, std::string &name, std::vector<SaveJob> &jobs, Reply &fail) {
    if (!req["item"].is_null()) {
        Item i;
        std::string why;
        if (!parse_item(req["item"], i, why)) {
            fail = bad(why);
            return false;
        }
        id = i.id;
        name = i.title;
        jobs.push_back(save_job(opt_.music_dir, id, to_row(i), "", "", 0, 0));
        return true;
    }
    if (!req["id"].is_string() || req["id"].str().empty()) {
        fail = bad("id: an album's or a playlist's id, or item, is required");
        return false;
    }
    id = dl_id(req["id"].string());
    bool downloaded;
    {
        std::lock_guard<std::mutex> lk(mu_);
        downloaded = dl_lists_.count(id) > 0;
    }
    std::vector<std::pair<TrackRow, bool>> rows;
    bool album = false, playlist = false;
    std::string title, by;
    if (downloaded) {   // the stored list: no network needed to read it
        struct Answer {
            std::vector<std::pair<TrackRow, bool>> rows;
            std::vector<DownloadRow> downloads;
            std::string err;
            bool ok = false;
        };
        auto a = std::make_shared<Answer>();
        if (!on_store([this, id, a] { a->ok = list_download_tracks(db_, id, a->rows, a->err) && list_downloads(db_, a->downloads, a->err); })) {
            fail = Reply::error("internal", "the store is not available");
            return false;
        }
        if (!a->ok) {
            fail = Reply::error("internal", "the store: " + a->err);
            return false;
        }
        rows = std::move(a->rows);
        for (const DownloadRow &d : a->downloads)
            if (d.id == id) {
                album = d.kind == "album";
                playlist = d.kind == "playlist";
                title = d.title;
            }
    } else {   // not downloaded: the list as YouTube Music gives it now, as `download` reads it
        BrowsePage page;
        std::string why;
        if (!read_list(id, page, why)) {
            fail = Reply::error("network", why);
            return false;
        }
        if (page.kind != "album" && page.kind != "playlist") {
            fail = bad("only an album or a playlist can be saved");
            return false;
        }
        for (const Item &i : page.items) rows.emplace_back(to_row(i), false);
        album = page.kind == "album";
        playlist = page.kind == "playlist";
        title = page.title;
        by = page.artist;
    }
    if (rows.empty()) {
        fail = Reply::error("not_found", "save: " + id + " has no tracks");
        return false;
    }
    name = title;
    if (album && by.empty()) by = album_artist(rows);
    if (!album) by.clear();
    if (playlist) by = "Various Artists";
    const bool numbered = album || playlist;
    const int of = int(rows.size());
    for (int n = 0; n < of; n++)
        jobs.push_back(save_job(opt_.music_dir, id, rows[size_t(n)].first, numbered ? title : "", by, numbered ? n + 1 : 0, of, playlist));
    return true;
}

// Drops the queued tracks of save `id`, lets the one in flight finish, and emits the final `stopped` event
// at once when nothing of it is running. True when a save of that id was queued or running.
bool Engine::save_stop(const std::string &id) {
    bool stopped = false;
    std::string ev;
    {
        std::lock_guard<std::mutex> lk(save_mu_);
        auto it = save_counts_.find(id);
        if (it != save_counts_.end()) {
            stopped = true;
            SaveCount &c = it->second;
            const size_t before = save_queue_.size();
            save_queue_.erase(std::remove_if(save_queue_.begin(), save_queue_.end(), [&](const SaveJob &j) { return j.save == id; }),
                              save_queue_.end());
            c.total -= int(before - save_queue_.size());
            c.stopped = true;
            if (c.done + c.failed >= c.total) {   // nothing of it is running: the end is now
                ev = save_event(id, c.title, c.done, c.failed, c.total, true, "");
                log_info("save " + id + ": stopped, " + std::to_string(c.done) + " saved, " + std::to_string(c.failed) + " failed");
                save_counts_.erase(it);
            }
        }
    }
    if (!ev.empty() && !closing_) server_.emit("save", ev);
    return stopped;
}

Reply Engine::save_command(Json req) {
    if (!req["stop"].is_null()) {   // the queued tracks go; the one in flight is finished
        if (!req["stop"].is_bool() || !req["stop"].boolean()) return bad("stop: true, or leave it out");
        std::string id;
        if (!req["item"].is_null()) {
            if (!req["item"].is_object() || !req["item"]["id"].is_string() || req["item"]["id"].str().empty()) return bad("item: an object with an id is required");
            id = req["item"]["id"].string();
        } else {
            if (!req["id"].is_string() || req["id"].str().empty()) return bad("id: an album's or a playlist's id, or item, is required");
            id = dl_id(req["id"].string());
        }
        const bool stopped = save_stop(id);
        Reply r;
        r.result = "{\"id\":" + json_quote(id) + ",\"stopped\":" + (stopped ? "true" : "false") + "}";
        return r;
    }
    std::vector<SaveJob> jobs;
    std::string id, name;
    Reply fail;
    if (!save_jobs(req, id, name, jobs, fail)) return fail;
    int total = int(jobs.size());
    {
        std::lock_guard<std::mutex> lk(save_mu_);
        auto it = save_counts_.find(id);
        if (it != save_counts_.end()) {
            total = it->second.total;   // already queued or running
        } else {
            SaveCount &c = save_counts_[id];
            c.total = total;
            c.title = name;
            for (SaveJob &j : jobs) save_queue_.push_back(std::move(j));
        }
    }
    save_cv_.notify_all();
    Reply r;
    r.result = "{\"id\":" + json_quote(id) + ",\"total\":" + std::to_string(total) + "}";
    return r;
}

Reply Engine::saves_command() {
    std::string items;
    {
        std::lock_guard<std::mutex> lk(save_mu_);
        for (const auto &[id, c] : save_counts_)
            items += std::string(items.empty() ? "" : ",") + "{\"id\":" + json_quote(id) + ",\"title\":" + json_quote(c.title) + ",\"done\":" + std::to_string(c.done) +
                     ",\"failed\":" + std::to_string(c.failed) + ",\"total\":" + std::to_string(c.total) + "}";
    }
    Reply r;
    r.result = "{\"items\":[" + items + "]}";
    return r;
}

// How many of a save's files are in the Music folder already, of how many it would write: the same jobs
// `save` builds, so the paths cannot differ. Reads a list that is not a download over the network.
Reply Engine::saved_command(Json req) {
    std::vector<SaveJob> jobs;
    std::string id, name;
    Reply fail;
    if (!save_jobs(req, id, name, jobs, fail)) return fail;
    int n = 0;
    for (const SaveJob &j : jobs) {
        struct stat st;
        if (::stat(j.path.c_str(), &st) == 0) n++;
    }
    Reply r;
    r.result = "{\"id\":" + json_quote(id) + ",\"saved\":" + std::to_string(n) + ",\"total\":" + std::to_string(jobs.size()) + "}";
    return r;
}

// ponytail: a failed track is not retried; the user saves again, which skips the files already there.
void Engine::save_run() {
    Http media, cover;   // the thread's own, so their connections stay alive
    for (;;) {
        SaveJob j;
        {
            std::unique_lock<std::mutex> lk(save_mu_);
            save_cv_.wait(lk, [&] { return save_quit_ || !save_queue_.empty(); });
            if (save_quit_) return;
            j = std::move(save_queue_.front());
            save_queue_.pop_front();
        }
        bool fetched = false;
        std::string err;
        const bool ok = save_one(j, media, cover, fetched, err);
        if (save_cancel_) return;
        if (!ok) log_warn("save " + j.track + ": " + err);
        else if (fetched) log_info("save " + j.track + ": " + j.path);
        std::string ev;
        {
            std::lock_guard<std::mutex> lk(save_mu_);
            SaveCount &c = save_counts_[j.save];
            (ok ? c.done : c.failed)++;
            const bool over = c.done + c.failed >= c.total;
            ev = save_event(j.save, c.title, c.done, c.failed, c.total, c.stopped && over, ok ? j.path : "");
            if (over) {
                log_info("save " + j.save + ": " + std::to_string(c.done) + " saved, " + std::to_string(c.failed) + " failed" + (c.stopped ? " (stopped)" : ""));
                save_counts_.erase(j.save);
            }
        }
        if (!closing_) server_.emit("save", ev);
        if (!fetched) continue;   // a file kept as it was asked nothing of the network
        std::unique_lock<std::mutex> lk(save_mu_);
        if (save_cv_.wait_for(lk, std::chrono::seconds(1), [&] { return save_quit_; })) return;
    }
}

// ponytail: the whole file is in memory twice while it is tagged (about 2 MB a minute of audio);
// write moov's replacement and the rest straight to the file if hour-long mixes make that matter.
bool Engine::save_one(SaveJob &j, Http &media, Http &cover, bool &fetched, std::string &err) {
    struct stat st;
    if (::stat(j.path.c_str(), &st) == 0) return true;   // the user's already: kept as it is
    const size_t slash = j.path.rfind('/');
    const std::string dir = j.path.substr(0, slash);
    if (!make_dirs(dir, err)) return false;
    fetched = true;
    std::vector<uint8_t> file;
    int64_t ms = 0;
    if (opt_.aac ? !opt_.aac(j.track, file, ms, err) : !fetch_aac(media, j.track, &save_cancel_, file, ms, err)) return false;
    j.tags.duration_ms = ms;
    if (!j.thumb.empty()) j.tags.cover_jpeg = fetch_cover(cover, j.thumb, &save_cancel_);
    std::vector<uint8_t> out;
    if (!tag_m4a(file, j.tags, out, err)) return false;
    file = {};
    const std::string part = dir + "/." + j.path.substr(slash + 1) + ".part";   // hidden from the Music app until whole
    {
        std::ofstream f(part, std::ios::binary | std::ios::trunc);
        f.write(reinterpret_cast<const char *>(out.data()), std::streamsize(out.size()));
        f.close();
        if (!f) {
            err = "write " + part + ": " + std::strerror(errno);
            std::remove(part.c_str());
            return false;
        }
    }
    ::chmod(part.c_str(), 0664);   // the umask may have taken the group's write off
    if (std::rename(part.c_str(), j.path.c_str()) != 0) {
        err = "rename " + part + ": " + std::strerror(errno);
        std::remove(part.c_str());
        return false;
    }
    return true;
}

}  // namespace bbm
