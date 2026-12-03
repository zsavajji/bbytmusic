// bbmusicd's wiring: the server's commands drive the player and InnerTube; the player's events go
// out to every client, to the store and to the system's now-playing.
//
// Threads. Server::run() is the caller's thread (run()). Each connection's reader thread runs its
// commands, network work included: the one InnerTube sits behind it_mu_. The player has its own
// threads and calls on_event() from its player thread, which only emits, keeps a little
// bookkeeping under mu_ and posts the rest to the worker. The worker thread does the store's
// writes, the radio's continuations, the now-playing calls, the idle exit and the quit.
// Locks are taken in the order mu_, then the Player's or the Server's own; never the other way.
#pragma once
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>

#include "audio/equalizer.h"
#include "innertube/browse.h"
#include "innertube/client.h"
#include "innertube/items.h"
#include "media/m4a_tags.h"
#include "platform/now_playing.h"
#include "engine/account.h"
#include "engine/np_art.h"
#include "engine/sponsor.h"
#include "engine/thumbs.h"
#include "net/http.h"
#include "player/player.h"
#include "server/server.h"
#include "store/db.h"
#include "stream/segment_cache.h"

namespace bbm {

// The sizes of the song cache the user can pick, in MB.
inline constexpr int kCacheMbChoices[] = {128, 256, 512, 1024, 2048};
inline bool valid_cache_mb(int64_t mb) {
    return std::find(std::begin(kCacheMbChoices), std::end(kCacheMbChoices), mb) != std::end(kCacheMbChoices);
}

struct EngineOptions {
    std::string data_dir;                   // engine.json, music.db, cache/
    std::string version = "0";
    SinkFactory sinks;                      // required
    SourceFactory sources;                  // empty: resolve() + make_source() behind the cache
    int64_t cache_bytes = int64_t(256) << 20;
    int64_t idle_exit_ms = 10 * 60 * 1000;  // nothing playing and no client this long: exit (at once when the last client leaves)
    // Where the now-playing overlay's cover is copied (it cannot read data_dir): a dot-folder in the
    // shared storage, which its group (1000_shared) reads and the Pictures app does not list. Needs
    // the access_shared permission; where it is not there (the host) no cover is sent.
    std::string np_art_dir = "/accounts/1000/shared/misc/.bbmusic";
    // SponsorBlock's segments of a video, on the worker thread; empty: fetch_segments() on the engine's Http.
    std::function<bool(const std::string &video_id, const std::vector<std::string> &categories,
                       std::vector<SkipSegment> &out, std::string &err)> segments;
    // The account's requests (the TV page, the token, the account's name); empty: an Http of its own.
    HttpSendFn account_http;
    // An album's or a playlist's tracks for `download`, the whole list (the id is already the browse id);
    // empty: read_list() asks YouTube Music, then the account.
    std::function<bool(const std::string &id, BrowsePage &out, std::string &err)> lists;
    // `save`'s folder: <music_dir>/BBMusic/<Artist>/<Album>/, the shared music folder the stock Music
    // app reads. Needs access_shared, as np_art_dir.
    std::string music_dir = "/accounts/1000/shared/music";
    // A track's AAC file (itag 140, whole) and its length, on the saver's thread; empty: resolve() and
    // ranged GETs. The tests' seam.
    std::function<bool(const std::string &id, std::vector<uint8_t> &file, int64_t &duration_ms, std::string &err)> aac;
};

// One track for the saver: the file it becomes and its tags (but the cover and the duration, which
// come with it).
struct SaveJob {
    std::string save;                 // the save's id: the download's, or the one track's
    std::string track, thumb, path;   // the track's id and cover url; the absolute path to write
    M4aTags tags;
};

class Engine {
public:
    explicit Engine(EngineOptions o);
    ~Engine();
    Engine(const Engine &) = delete;
    Engine &operator=(const Engine &) = delete;

    // Opens the store, restores the queue (paused), listens and writes engine.json.
    bool start(std::string &err);
    void run();    // blocks until quit, stop() or the idle exit; saves the state on the way out
    void stop();   // any thread

    int port() const { return server_.port(); }
    const std::string &token() const { return server_.token(); }
    int media_fetches() const { return cache_.fetches; }   // what the cache could not serve

private:
    // commands.cpp
    void add_commands();
    Reply status();
    Reply play(Json req);
    Reply radio_command();
    Reply queue_add(Json req);
    Reply resume(bool toggle);
    std::string mode_json();   // the payload of a mode event: repeat and eq
    // Runs one InnerTube call under it_mu_, then hands its visitor data to resolve() once.
    // First, on the first start, the country is asked for (once per process).
    bool yt_call(const std::function<bool(InnerTube &, std::string &)> &call, std::string &err);
    void set_region(const std::string &gl);   // it_mu_ held: use it and keep it
    void detect_region();                     // it_mu_ held
    // events.cpp
    void on_event(const PlayerEvent &e);
    void on_np_command(const std::string &c);
    void np_update(const PlayerStatus &s, bool send_meta);       // worker
    void np_art(const std::string &url);                         // worker
    void history_end();                                          // mu_ held
    void radio_first(const std::string &id, uint64_t gen);       // not under mu_
    void radio_more();
    void radio_append(const std::vector<Item> &items);           // mu_ held
    // skip.cpp
    Reply skip_command(Json req);
    void skip_new_track(const std::string &id);                  // mu_ held
    void skip_fetch(const std::string &id, std::vector<std::string> cats);
    void skip_check(const PlayerStatus &s);                      // not under mu_
    // lyrics_cmd.cpp
    Reply lyrics_command(Json req);
    // account_cmd.cpp
    Reply account_command(Json req);
    std::string account_json();   // the fields of the account event and of the command's result, no braces
    // favorites.cpp: the favourites, a list of tracks the user likes; nothing is downloaded for them
    Reply favorites_command();
    Reply favorite_command(Json req);
    void fav_restore();                          // start-up: the stored favourites
    void fav_event(const std::string &id, bool on);   // `offline` is whether a download holds the track whole
    bool on_store(std::function<void()> job);    // runs job on the worker and waits; false: no store, or too slow
    // downloads.cpp: the downloads (an album, a playlist or one song) and the downloader that serves them
    Reply downloads_command();
    Reply download_command(Json req);
    Reply download_pause_command(Json req);      // `download` with `paused`
    Reply download_tracks_command(Json req);
    Reply offline_command();
    void dl_restore();                           // start-up: the stored downloads are kept and queued
    std::string dl_id(const std::string &raw);   // the id a request means: one already downloaded as it is, else its browse id
    std::string dl_state(const std::string &id);   // "id","on","total","offline","paused" from dl_lists_, done_ and dl_paused_, no braces
    void dl_event(const std::string &id, const std::string &track = "");   // dl_state() as a `download` event; `track`: the one that completed
    bool read_list(const std::string &id, BrowsePage &page, std::string &err);   // every track, up to 500
    void dl_enqueue(const std::string &id);
    void dl_requeue();                           // every download track that is not whole yet
    void dl_download();                          // the downloader thread
    void dl_fetch(const std::string &id);        // one track into the cache; marks it offline when whole
    bool wanted(const std::string &id);          // mu_ held: a track of some download
    bool fetchable(const std::string &id);       // mu_ held: a track of some download that is not paused
    void keep_update();                          // the cache keeps the tracks of every download
    // save.cpp: "Save to Music", tagged .m4a files in music_dir
    Reply save_command(Json req);
    Reply saves_command();
    Reply saved_command(Json req);
    bool save_jobs(Json req, std::string &id, std::string &name, std::vector<SaveJob> &jobs, Reply &fail);
    bool save_stop(const std::string &id);   // true when a save of that id was queued or running
    void save_run();   // the saver thread
    // True when the file is there (written now, or kept); `fetched`: the network was asked.
    bool save_one(SaveJob &j, Http &media, Http &cover, bool &fetched, std::string &err);
    // library.cpp
    bool tv_call(const std::string &host, const std::string &endpoint, const std::string &fields, JsonDoc &out, Reply &fail);
    Reply tv_browse(const std::string &id);          // a library tab, or a playlist, as a browse result
    Reply tv_browse_more(const std::string &token);  // `token` still carries its "tvf:" or "tvp:" prefix
    bool tv_page(const std::string &id, BrowsePage &page, Reply &fail);          // the same, as a page
    bool tv_page_more(const std::string &token, BrowsePage &page, Reply &fail);
    Reply like_command(Json req);
    // engine.cpp
    void post(std::function<void()> job);
    void work();
    bool idle_check();   // worker: true when it is time to exit
    std::unique_ptr<Source> open_source(const Track &t, std::string &err);
    void restore();
    void save_queue();                                           // worker
    void save_state(const PlayerStatus &s);                      // worker
    void save_duration(const PlayerStatus &s);                   // worker
    Item item_for(const Track &t);                               // mu_ held

    static constexpr int kArtSize = 544;   // the cover now-playing asks for: the file Now Playing shows

    EngineOptions opt_;
    Server server_;
    Db db_;
    bool db_ok_ = false;
    SegmentCache cache_;

    std::mutex it_mu_;   // the InnerTube: one request at a time
    std::mutex lyrics_mu_;   // lyrics_http_ (LRCLIB): one request at a time, from the readers
    Http lyrics_http_;
    InnerTube yt_;
    bool visitor_shared_ = false;
    bool region_known_ = false;   // stored, chosen, or detection was tried: it is not tried again

    std::mutex mu_;      // what follows, up to the worker's queue
    std::map<std::string, Item> items_;   // everything known of the queued tracks, by id
    uint64_t radio_gen_ = 0;              // one per play: an older radio answer is thrown away
    std::string radio_next_, radio_asked_;   // the next page's continuation; the one asked for
    std::string hist_id_;                 // the track being listened to, and for how long
    int64_t hist_ms_ = 0, hist_pos_ = 0;
    std::chrono::steady_clock::time_point last_save_;
    std::vector<std::string> skip_cats_;  // the categories skipped; empty: SponsorBlock is off
    std::string skip_track_;              // the current track, and its segments
    std::vector<SkipSegment> skip_segs_;
    std::set<std::string> fav_ids_;       // the favourites
    std::map<std::string, std::vector<std::string>> dl_lists_;   // the downloads: id to its track ids, in order
    std::set<std::string> dl_paused_;     // the downloads that are paused: kept, but not fetched
    std::set<std::string> done_;          // download tracks known to be whole in the cache
    int64_t skip_last_to_ = -1;           // the segment skipped last, so as not to skip it twice
    std::chrono::steady_clock::time_point skip_last_at_;

    // worker only
    std::set<std::string> saved_tracks_;
    Http sponsor_http_;   // the segments' fetches
    NowPlaying np_;
    bool np_started_ = false, np_failed_ = false;
    Item np_item_;
    NpArt np_art_{opt_.np_art_dir};
    // What the overlay was last sent of the track: sent again when the Next button, the duration or the cover differ.
    bool np_sent_next_ = false;
    int64_t np_sent_ms_ = 0;
    std::string np_sent_art_, np_sent_line_;   // the cover; the artist line ("Title – Artist" off Bluetooth)
    std::atomic<bool> np_revoked_{false};
    std::chrono::steady_clock::time_point idle_since_;
    bool idle_ = false;
    bool had_client_ = false;   // at the last idle_check()
    bool played_ = false;       // worker: a track played in this run, so a pause is the user's, not the restored queue's
    std::atomic<bool> keep_paused_{true};   // the `keep_paused` setting

    std::mutex wq_mu_;
    std::condition_variable wq_cv_;
    std::deque<std::function<void()>> jobs_;
    bool worker_quit_ = false;
    std::thread worker_;
    std::atomic<bool> closing_{false};

    // The downloader of the downloads: one track at a time into the cache.
    std::thread dl_thread_;
    std::mutex dl_mu_;
    std::condition_variable dl_cv_;
    std::deque<std::string> dl_queue_;
    bool dl_quit_ = false;
    Source *dl_src_ = nullptr;   // the source being read, so that the destructor can cancel it

    // The saver: one track at a time into music_dir.
    struct SaveCount {
        int done = 0, failed = 0, total = 0;
        std::string title;      // the list's or the song's, for the UI to name it
        bool stopped = false;   // `save` with stop: the queued tracks are gone, the one in flight ends it
    };
    std::thread save_thread_;
    std::mutex save_mu_;
    std::condition_variable save_cv_;
    std::deque<SaveJob> save_queue_;
    std::map<std::string, SaveCount> save_counts_;   // the saves queued or running, by id
    bool save_quit_ = false;
    std::atomic<bool> save_cancel_{false};   // the requests' cancel flag: set once, at the end

    std::unique_ptr<Account> account_;   // its on_change emits and posts: guarded by closing_
    Equalizer eq_;                     // the player's thread uses it through the sink
    std::unique_ptr<Thumbs> thumbs_;   // its ready() emits through server_ and posts to the worker
    std::unique_ptr<Player> player_;   // last: its threads call into everything above
};

// library.cpp: the ids the account answers (its library tabs and Liked Music).
bool library_id(const std::string &id);

}  // namespace bbm
