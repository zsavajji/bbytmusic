// Engine: the downloads. An album or a playlist is read whole (up to 500 tracks), a song, video or
// episode is one track; each is stored, and its tracks go through the downloader below, one at a
// time, into the song cache, which keeps them. Only download tracks are kept and counted offline.
#include <ctime>

#include "engine/engine.h"
#include "engine/item_json.h"
#include "innertube/browse.h"
#include "store/downloads_store.h"
#include "util/log.h"

namespace bbm {
namespace {

constexpr size_t kMaxTracks = 500;
constexpr int64_t kRoomMargin = int64_t(16) << 20;   // about a long song: less room than this is a full cache

Reply bad(std::string why) { return Reply::error("bad_request", std::move(why)); }

// The request's id as it was sent, or "" with `fail` set.
std::string request_id(Json req, Reply &fail) {
    if (!req["id"].is_string() || req["id"].str().empty()) {
        fail = bad("id: a browse id is required");
        return "";
    }
    return req["id"].string();
}

}  // namespace

// A video id can start with "PL": what is downloaded under the raw id wins over the browse id.
std::string Engine::dl_id(const std::string &raw) {
    std::lock_guard<std::mutex> lk(mu_);
    return dl_lists_.count(raw) ? raw : browse_id(raw);
}

// Every page of the list: the web client's, or the account's for what the web client cannot see.
// A page that is not an album's or a playlist's is returned as it is, without its continuations.
bool Engine::read_list(const std::string &id, BrowsePage &page, std::string &err) {
    BrowsePage raw;
    bool tv = library_id(id);
    Reply fail;
    if (opt_.lists) {
        if (!opt_.lists(id, raw, err)) return false;
    } else {
        if (tv) {
            if (!tv_page(id, raw, fail)) {
                err = fail.message;
                return false;
            }
        } else if (!yt_call([&](InnerTube &yt, std::string &e) { return browse(yt, id, raw, e); }, err)) {
            // a private playlist is not the anonymous client's to see; the account's token sees it
            if (!account_->info().in || id.compare(0, 2, "VL") != 0 || !tv_page(id, raw, fail)) return false;
            err.clear();
            tv = true;
        }
        // ponytail: the cap counts what the pages hold before the episodes are dropped; fine for albums and playlists
        while (!raw.continuation.empty() && (raw.kind == "album" || raw.kind == "playlist") && raw.items.size() < kMaxTracks) {
            BrowsePage more;
            const std::string c = raw.continuation;
            if (tv) {
                if (!tv_page_more(c, more, fail)) {
                    err = fail.message;
                    return false;
                }
            } else if (!yt_call([&](InnerTube &yt, std::string &e) { return browse_more(yt, c, more, e); }, err)) {
                return false;
            }
            for (Item &i : more.items) raw.items.push_back(std::move(i));
            raw.continuation = std::move(more.continuation);
        }
    }
    page = std::move(raw);
    std::vector<Item> kept;
    std::set<std::string> seen;
    for (Item &i : page.items) {
        if (kept.size() >= kMaxTracks) break;
        if (playable(i) && i.kind != "episode" && seen.insert(i.id).second) kept.push_back(std::move(i));
    }
    page.items = std::move(kept);
    return true;
}

std::string Engine::dl_state(const std::string &id) {
    std::lock_guard<std::mutex> lk(mu_);
    auto it = dl_lists_.find(id);
    int offline = 0;
    if (it != dl_lists_.end())
        for (const std::string &t : it->second) offline += done_.count(t) ? 1 : 0;
    return "\"id\":" + json_quote(id) + ",\"on\":" + (it != dl_lists_.end() ? "true" : "false") + ",\"total\":" +
           std::to_string(it != dl_lists_.end() ? it->second.size() : 0) + ",\"offline\":" + std::to_string(offline) +
           ",\"paused\":" + (it != dl_lists_.end() && dl_paused_.count(id) ? "true" : "false");
}

void Engine::dl_event(const std::string &id, const std::string &track) {
    if (closing_) return;
    server_.emit("download", dl_state(id) + (track.empty() ? "" : ",\"track\":" + json_quote(track)));
}

Reply Engine::downloads_command() {
    struct Answer {
        std::vector<DownloadRow> rows;
        std::string err;
        bool ok = false;
    };
    auto a = std::make_shared<Answer>();
    if (!on_store([this, a] { a->ok = list_downloads(db_, a->rows, a->err); })) return Reply::error("internal", "the store is not available");
    if (!a->ok) return Reply::error("internal", "the store: " + a->err);
    std::string out = "{\"items\":[";
    for (size_t i = 0; i < a->rows.size(); i++) {
        const DownloadRow &d = a->rows[i];
        out += std::string(i ? "," : "") + "{\"id\":" + json_quote(d.id) + ",\"kind\":" + json_quote(d.kind) + ",\"title\":" +
               json_quote(d.title) + ",\"subtitle\":" + json_quote(d.subtitle) + ",\"thumb\":" + json_quote(d.thumb) +
               ",\"added_at\":" + std::to_string(d.added_at) + ",\"total\":" + std::to_string(d.total) + ",\"offline\":" +
               std::to_string(d.offline) + ",\"paused\":" + (d.paused ? "true" : "false") + "}";
    }
    Reply r;
    r.result = out + "]}";
    return r;
}

Reply Engine::download_command(Json req) {
    if (!req["on"].is_null() && !req["on"].is_bool()) return bad("on: a boolean");
    if (!req["paused"].is_null()) {
        if (!req["paused"].is_bool()) return bad("paused: a boolean");
        if (!req["on"].is_null() || !req["item"].is_null()) return bad("paused: not together with on or item");
        return download_pause_command(req);
    }
    Item song;   // the `item` form: one song, video or episode, downloaded as a list of one
    std::string id, why;
    const bool single = !req["item"].is_null();
    if (single) {
        if (!parse_item(req["item"], song, why)) return bad(why);
        id = song.id;
    } else {
        Reply fail;
        id = request_id(req, fail);
        if (id.empty()) return fail;
        id = dl_id(id);
    }
    Reply r;
    if (req["on"].is_null()) {   // a question, not a change
        r.result = "{" + dl_state(id) + "}";
        return r;
    }
    auto err = std::make_shared<std::string>();
    auto stored = std::make_shared<bool>(false);
    if (!req["on"].boolean()) {
        if (!on_store([this, id, err, stored] { *stored = remove_download(db_, id, *err); }))
            return Reply::error("internal", "the store is not available");
        if (!*stored) return Reply::error("internal", "the store: " + *err);
        {
            std::lock_guard<std::mutex> lk(mu_);
            std::vector<std::string> old = std::move(dl_lists_[id]);
            dl_lists_.erase(id);
            dl_paused_.erase(id);
            for (const std::string &t : old)
                if (!wanted(t)) done_.erase(t);
        }
        keep_update();
        dl_requeue();   // its room may be what the waiting ones need
        dl_event(id);
        if (save_stop(id)) log_info("download " + id + ": removed, its copy into Music stopped");
        r.result = "{" + dl_state(id) + "}";
        return r;
    }

    DownloadRow d;
    d.id = id;
    d.added_at = int64_t(std::time(nullptr));
    std::vector<TrackRow> rows;
    std::vector<std::string> ids;
    if (single) {
        d.kind = song.kind;
        d.title = song.title;
        d.subtitle = song.artist.empty() ? song.subtitle : song.artist;
        d.thumb = song.thumb;
        rows.push_back(to_row(song));
        ids.push_back(song.id);
    } else {
        {   // a song's download has no list to read again
            std::lock_guard<std::mutex> lk(mu_);
            auto it = dl_lists_.find(id);
            if (it != dl_lists_.end() && it->second.size() == 1 && it->second[0] == id) {
                r.result = "{" + dl_state(id) + "}";
                return r;
            }
        }
        BrowsePage page;
        if (!read_list(id, page, why)) return Reply::error("network", why);
        if (page.kind != "album" && page.kind != "playlist") return bad("only an album or a playlist can be downloaded");
        if (page.items.empty()) return Reply::error("not_found", "download: " + id + " has no tracks");
        d.kind = page.kind;
        d.title = page.title;
        d.subtitle = page.subtitle.empty() ? page.artist : page.subtitle;
        d.thumb = page.thumb;
        for (const Item &i : page.items) {
            rows.push_back(to_row(i));
            ids.push_back(i.id);
        }
    }
    // done_ is read on the worker, in order with the downloader's marks, so none is lost between the two
    if (!on_store([this, d, rows, err, stored] {
            std::set<std::string> offline;
            {
                std::lock_guard<std::mutex> lk(mu_);
                for (const TrackRow &t : rows)
                    if (done_.count(t.id)) offline.insert(t.id);
            }
            *stored = put_download(db_, d, rows, offline, *err);
        }))
        return Reply::error("internal", "the store is not available");
    if (!*stored) return Reply::error("internal", "the store: " + *err);
    std::vector<std::string> todo;
    {
        std::lock_guard<std::mutex> lk(mu_);
        std::vector<std::string> old = std::move(dl_lists_[id]);
        dl_lists_[id] = ids;
        for (const std::string &t : old)   // a refresh: what is no longer in the list is no longer ours
            if (!wanted(t)) done_.erase(t);
        for (const std::string &t : ids)
            if (!done_.count(t) && fetchable(t)) todo.push_back(t);   // a paused download queues nothing
    }
    keep_update();
    for (const std::string &t : todo) dl_enqueue(t);
    dl_event(id);
    log_info("download " + id + ": " + std::to_string(ids.size()) + (single ? " track (one " + song.kind + ")" : " tracks"));
    r.result = "{" + dl_state(id) + "}";
    return r;
}

// Pause keeps what is whole and stops the fetching, the song in flight too (dl_fetch looks between segments);
// resume queues what is missing. Stored first, so that it holds across a restart.
Reply Engine::download_pause_command(Json req) {
    Reply fail;
    std::string id = request_id(req, fail);
    if (id.empty()) return fail;
    id = dl_id(id);
    const bool paused = req["paused"].boolean();
    {
        std::lock_guard<std::mutex> lk(mu_);
        if (!dl_lists_.count(id)) return Reply::error("not_found", "download: " + id + " is not downloaded");
    }
    auto err = std::make_shared<std::string>();
    auto stored = std::make_shared<bool>(false);
    if (!on_store([this, id, paused, err, stored] { *stored = set_download_paused(db_, id, paused, *err); }))
        return Reply::error("internal", "the store is not available");
    if (!*stored) return Reply::error("internal", "the store: " + *err);
    std::vector<std::string> todo;
    {
        std::lock_guard<std::mutex> lk(mu_);
        auto it = dl_lists_.find(id);
        if (it == dl_lists_.end()) return Reply::error("not_found", "download: " + id + " was removed");
        if (paused) {
            dl_paused_.insert(id);
        } else {
            dl_paused_.erase(id);
            for (const std::string &t : it->second)
                if (!done_.count(t)) todo.push_back(t);
        }
    }
    for (const std::string &t : todo) dl_enqueue(t);
    dl_event(id);
    log_info("download " + id + (paused ? " paused" : " resumed"));
    Reply r;
    r.result = "{" + dl_state(id) + "}";
    return r;
}

Reply Engine::download_tracks_command(Json req) {
    Reply fail;
    const std::string raw = request_id(req, fail);
    if (raw.empty()) return fail;
    const std::string id = dl_id(raw);
    if (!db_ok_) return Reply::error("internal", "the store is not available");
    {
        std::lock_guard<std::mutex> lk(mu_);
        if (!dl_lists_.count(id)) return Reply::error("not_found", "download: " + id + " is not downloaded");
    }
    struct Answer {
        std::vector<std::pair<TrackRow, bool>> rows;
        std::string err;
        bool ok = false;
    };
    auto a = std::make_shared<Answer>();
    if (!on_store([this, id, a] { a->ok = list_download_tracks(db_, id, a->rows, a->err); }))
        return Reply::error("internal", "the store is not available");
    if (!a->ok) return Reply::error("internal", "the store: " + a->err);
    std::string out = "{\"items\":[";
    for (size_t i = 0; i < a->rows.size(); i++) {
        std::string j = item_json(from_row(a->rows[i].first));
        j.pop_back();   // the closing brace
        out += std::string(i ? "," : "") + j + ",\"offline\":" + (a->rows[i].second ? "true" : "false") + "}";
    }
    Reply r;
    r.result = out + "]}";
    return r;
}

// Start-up, before any thread runs: the downloads' tracks are kept, and the ones not whole yet are downloaded.
void Engine::dl_restore() {
    std::vector<std::pair<std::string, std::string>> all;
    std::set<std::string> offline;
    std::string err;
    if (!all_download_tracks(db_, all, offline, err)) {
        log_warn("downloads: " + err);
        return;
    }
    std::set<std::string> paused;
    if (!paused_downloads(db_, paused, err)) log_warn("downloads: " + err);   // none paused: they are fetched
    std::vector<std::string> todo;
    {
        std::lock_guard<std::mutex> lk(mu_);
        dl_paused_ = std::move(paused);
        for (const auto &[dl, track] : all) {
            dl_lists_[dl].push_back(track);
            if (!offline.count(track) && !dl_paused_.count(dl)) todo.push_back(track);
        }
        done_.insert(offline.begin(), offline.end());
    }
    keep_update();
    // a track that is whole in the cache but not marked here is queued too: the downloader finds it whole and marks it
    for (const std::string &t : todo) dl_enqueue(t);
    log_info("downloads: " + std::to_string(dl_lists_.size()) + ", " + std::to_string(all.size()) + " tracks");
}

Reply Engine::offline_command() {
    std::set<std::string> ids, own;   // sorted
    {
        std::lock_guard<std::mutex> lk(mu_);
        for (const auto &[dl, list] : dl_lists_) {
            for (const std::string &t : list)
                if (done_.count(t)) ids.insert(t);
            if (list.size() == 1 && list[0] == dl && done_.count(dl)) own.insert(dl);   // a song's own download
        }
    }
    auto arr = [](const std::set<std::string> &v) {
        std::string a = "[";
        for (const std::string &t : v) a += (a.back() == '[' ? "" : ",") + json_quote(t);
        return a + "]";
    };
    Reply r;
    r.result = "{\"ids\":" + arr(ids) + ",\"own\":" + arr(own) + "}";
    return r;
}

bool Engine::wanted(const std::string &id) {
    for (const auto &[dl, ids] : dl_lists_)
        if (std::find(ids.begin(), ids.end(), id) != ids.end()) return true;
    return false;
}

bool Engine::fetchable(const std::string &id) {
    for (const auto &[dl, ids] : dl_lists_)
        if (!dl_paused_.count(dl) && std::find(ids.begin(), ids.end(), id) != ids.end()) return true;
    return false;
}

// Under mu_, so that two changes reach the cache in the order they were made (the cache's lock is a leaf).
void Engine::keep_update() {
    std::lock_guard<std::mutex> lk(mu_);
    std::set<std::string> kept;
    for (const auto &[dl, ids] : dl_lists_) kept.insert(ids.begin(), ids.end());
    cache_.set_kept(std::move(kept));
}

void Engine::dl_enqueue(const std::string &id) {
    {
        std::lock_guard<std::mutex> lk(dl_mu_);
        if (std::find(dl_queue_.begin(), dl_queue_.end(), id) != dl_queue_.end()) return;
        dl_queue_.push_back(id);
    }
    dl_cv_.notify_all();
}

void Engine::dl_requeue() {
    std::vector<std::string> ids;
    {
        std::lock_guard<std::mutex> lk(mu_);
        for (const auto &[dl, list] : dl_lists_) {
            if (dl_paused_.count(dl)) continue;
            for (const std::string &id : list)
                if (!done_.count(id)) ids.push_back(id);
        }
    }
    for (const std::string &id : ids) dl_enqueue(id);
}

// ponytail: a failed download is retried only at the next engine start, after the download is added again or
// after a cap change; a network-is-back trigger if that proves too little.
void Engine::dl_download() {
    for (;;) {
        std::string id;
        {
            std::unique_lock<std::mutex> lk(dl_mu_);
            dl_cv_.wait(lk, [&] { return dl_quit_ || !dl_queue_.empty(); });
            if (dl_quit_) return;
            id = std::move(dl_queue_.front());
            dl_queue_.pop_front();
        }
        bool want;
        {
            std::lock_guard<std::mutex> lk(mu_);
            want = fetchable(id);   // a paused or removed download's track is dropped from the queue here
        }
        if (!want) continue;   // no pause for it: a paused album's tracks must not hold the queue up
        dl_fetch(id);
        std::unique_lock<std::mutex> lk(dl_mu_);
        if (dl_cv_.wait_for(lk, std::chrono::seconds(1), [&] { return dl_quit_; })) return;
    }
}

void Engine::dl_fetch(const std::string &id) {
    std::string why;
    int segments = 0;
    if (!cache_.complete(id)) {
        Track t;
        t.id = id;
        std::string err;
        std::unique_ptr<Source> src = opt_.sources ? opt_.sources(t, err) : open_source(t, err);
        if (!src) {
            why = "open: " + err;
        } else {
            {
                std::lock_guard<std::mutex> lk(dl_mu_);
                dl_src_ = src.get();
            }
            for (int i = 0, n = src->segment_count(); i < n; i++) {
                {
                    std::lock_guard<std::mutex> lk(dl_mu_);
                    if (dl_quit_) break;
                }
                {   // paused or removed: the song in flight stops too, what was read stays in the cache
                    std::lock_guard<std::mutex> lk(mu_);
                    if (!fetchable(id)) {
                        why = "paused or removed";
                        break;
                    }
                }
                Segment seg;
                if (!src->read(i, seg, err)) {
                    why = "read " + std::to_string(i) + ": " + err;
                    break;
                }
                segments++;
            }
            {
                std::lock_guard<std::mutex> lk(dl_mu_);
                dl_src_ = nullptr;
            }
            src.reset();   // unpins the track
        }
    }
    if (closing_) return;
    if (!cache_.complete(id)) {
        log_info("download " + id + " not offline: " + (why.empty() ? "does not fit in the cache" : why));
        // The kept tracks fill the cache: every other one would be fetched whole and dropped too. The queue
        // waits for room: a bigger cap, or a download removed (dl_requeue()).
        if (why.empty() && cache_.kept_bytes() + kRoomMargin > cache_.cap()) {
            std::lock_guard<std::mutex> lk(dl_mu_);
            log_info("downloads: the cache is full, " + std::to_string(dl_queue_.size()) + " tracks wait for room");
            dl_queue_.clear();
        }
        return;
    }
    if (segments) log_info("download " + id + " downloaded, " + std::to_string(segments) + " segments");
    std::vector<std::string> downloads;   // the ones that hold it
    {
        std::lock_guard<std::mutex> lk(mu_);
        if (!wanted(id)) return;   // removed meanwhile
        done_.insert(id);
        for (const auto &[dl, ids] : dl_lists_)
            if (std::find(ids.begin(), ids.end(), id) != ids.end()) downloads.push_back(dl);
    }
    post([this, id] {
        std::string err;
        if (db_ok_ && !set_track_offline(db_, id, err)) log_warn("store: " + err);
    });
    for (const std::string &dl : downloads) dl_event(dl, id);
}

}  // namespace bbm
