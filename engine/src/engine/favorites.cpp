// Engine: the favourites. A favourite is only a list entry in the store: nothing is downloaded for it
// (that is a download, downloads.cpp). Its `offline` is whether a download holds the track whole.
#include <ctime>
#include <future>

#include "engine/engine.h"
#include "engine/item_json.h"
#include "store/favorites_store.h"
#include "util/log.h"

namespace bbm {
namespace {

Reply bad(std::string why) { return Reply::error("bad_request", std::move(why)); }

}  // namespace

bool Engine::on_store(std::function<void()> job) {
    if (!db_ok_) return false;
    auto done = std::make_shared<std::promise<void>>();   // shared: the job may run after the wait gave up
    std::future<void> f = done->get_future();
    post([job = std::move(job), done] {   // the store is the worker's alone
        job();
        done->set_value();
    });
    return f.wait_for(std::chrono::seconds(3)) == std::future_status::ready;
}

void Engine::fav_event(const std::string &id, bool on) {
    if (closing_) return;
    size_t n;
    bool offline;
    {
        std::lock_guard<std::mutex> lk(mu_);
        n = fav_ids_.size();
        offline = done_.count(id) != 0;
    }
    server_.emit("favorite", "\"id\":" + json_quote(id) + ",\"on\":" + (on ? "true" : "false") + ",\"offline\":" +
                                 (offline ? "true" : "false") + ",\"count\":" + std::to_string(n));
}

Reply Engine::favorites_command() {
    struct Answer {
        std::vector<FavoriteRow> rows;
        std::string err;
        bool ok = false;
    };
    auto a = std::make_shared<Answer>();
    if (!on_store([this, a] { a->ok = list_favorites(db_, a->rows, a->err); })) return Reply::error("internal", "the store is not available");
    if (!a->ok) return Reply::error("internal", "the store: " + a->err);
    std::set<std::string> done;
    {
        std::lock_guard<std::mutex> lk(mu_);
        done = done_;
    }
    std::string out = "{\"items\":[";
    for (size_t i = 0; i < a->rows.size(); i++) {
        std::string j = item_json(from_row(a->rows[i].track));
        j.pop_back();   // the closing brace
        out += (i ? "," : "") + j + ",\"added_at\":" + std::to_string(a->rows[i].added_at) + ",\"offline\":" +
               (done.count(a->rows[i].track.id) ? "true" : "false") + "}";
    }
    Reply r;
    r.result = out + "]}";
    return r;
}

Reply Engine::favorite_command(Json req) {
    Item item;
    std::string id = req["id"].string(), why;
    const bool has_item = !req["item"].is_null();
    if (has_item) {
        if (!parse_item(req["item"], item, why)) return bad(why);
        id = item.id;
    }
    if (id.empty()) return bad("id or item is required");
    auto reply = [&](bool on) {
        Reply r;
        r.result = "{\"id\":" + json_quote(id) + ",\"on\":" + (on ? "true" : "false") + "}";
        return r;
    };
    if (!req["on"].is_bool()) {   // a question, not a change
        std::lock_guard<std::mutex> lk(mu_);
        return reply(fav_ids_.count(id) != 0);
    }
    const bool on = req["on"].boolean();
    if (on && !has_item) return bad("item: an item is required to add a favourite");
    auto err = std::make_shared<std::string>();
    auto stored = std::make_shared<bool>(false);
    const TrackRow row = on ? to_row(item) : TrackRow{};
    const int64_t now = int64_t(std::time(nullptr));
    if (!on_store([this, on, id, row, now, err, stored] {
            *stored = on ? add_favorite(db_, row, now, *err) : remove_favorite(db_, id, *err);
        }))
        return Reply::error("internal", "the store is not available");
    if (!*stored) return Reply::error("internal", "the store: " + *err);
    {
        std::lock_guard<std::mutex> lk(mu_);
        if (on)
            fav_ids_.insert(id);
        else
            fav_ids_.erase(id);
    }
    fav_event(id, on);
    return reply(on);
}

// Start-up, before any thread runs.
void Engine::fav_restore() {
    std::vector<FavoriteRow> rows;
    std::string err;
    if (!list_favorites(db_, rows, err)) {
        log_warn("favorites: " + err);
        return;
    }
    {
        std::lock_guard<std::mutex> lk(mu_);
        for (const FavoriteRow &r : rows) fav_ids_.insert(r.track.id);
    }
    log_info("favorites: " + std::to_string(rows.size()));
}

}  // namespace bbm
