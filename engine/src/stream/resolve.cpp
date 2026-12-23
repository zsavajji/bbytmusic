#include "stream/resolve.h"

#include <chrono>
#include <mutex>
#include <span>
#include <thread>

#include "net/http.h"
#include "util/json.h"
#include "util/log.h"

namespace bbm {
namespace {

// The visitor data comes from a WEB_REMIX search, as tools/gates/player_matrix.py gets it.
const char kWebRemixVersion[] = "1.20261213.16.00";
const char kWebUa[] = "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) "
                      "Chrome/140.0.0.0 Safari/537.36";
const int kItags[] = {251, 250, 249, 140};  // Opus best first; AAC only without Opus
const int kAacItags[] = {140};

std::mutex g_visitor_mutex;
std::string g_visitor;
std::mutex g_reload_mutex;
std::string g_reload_id, g_reload_token;   // the last one asked for; another video's replaces it

std::string reload_token(const std::string &video_id) {
    std::lock_guard<std::mutex> lock(g_reload_mutex);
    return g_reload_id == video_id ? g_reload_token : "";
}

std::string visitor_data(Http &http) {
    std::lock_guard<std::mutex> lock(g_visitor_mutex);
    if (!g_visitor.empty()) return g_visitor;
    HttpRequest req;
    req.method = "POST";
    req.url = "https://music.youtube.com/youtubei/v1/search?prettyPrint=false";
    req.headers = {{"Content-Type", "application/json"}, {"User-Agent", kWebUa}, {"Origin", "https://music.youtube.com"}};
    req.body = std::string("{\"context\":{\"client\":{\"clientName\":\"WEB_REMIX\",\"clientVersion\":\"") +
               kWebRemixVersion + "\",\"hl\":\"en\",\"gl\":\"US\"}},\"query\":\"test\"}";
    HttpResponse r = http.send(req);
    JsonDoc doc;
    std::string err;
    if (r.ok() && JsonDoc::parse(r.body, doc, err)) g_visitor = doc.root()["responseContext"]["visitorData"].string();
    if (g_visitor.empty())
        log_warn("resolve: no visitor data (" + (r.error.empty() ? "http " + std::to_string(r.status) : r.error) +
                 "); asking /player without it");
    return g_visitor;
}

}  // namespace

std::string player_body(const PlayerClient &c, const std::string &video_id, const std::string &visitor,
                        const std::string &reload_token) {
    std::string ctx = "{\"clientName\":" + json_quote(c.name) + ",\"clientVersion\":" + json_quote(c.version) +
                      ",\"hl\":\"en\",\"gl\":\"US\",\"userAgent\":" + json_quote(c.user_agent);
    if (!visitor.empty()) ctx += ",\"visitorData\":" + json_quote(visitor);
    const std::pair<const char *, const char *> extra[] = {
        {"deviceMake", c.device_make}, {"deviceModel", c.device_model}, {"osName", c.os_name}, {"osVersion", c.os_version}};
    for (auto [key, value] : extra)
        if (*value) ctx += std::string(",\"") + key + "\":" + json_quote(value);
    if (c.android_sdk) ctx += ",\"androidSdkVersion\":" + std::to_string(c.android_sdk);
    return "{\"context\":{\"client\":" + ctx + "}},\"videoId\":" + json_quote(video_id) +
           ",\"contentCheckOk\":true,\"racyCheckOk\":true" +
           (reload_token.empty() ? "" : ",\"playbackContext\":{\"reloadPlaybackContext\":{\"reloadPlaybackParams\":{\"token\":" +
                                            json_quote(reload_token) + "}}}") + "}";
}

void set_reload_token(const std::string &video_id, std::string token) {
    std::lock_guard<std::mutex> lock(g_reload_mutex);
    g_reload_id = video_id;
    g_reload_token = std::move(token);
}

bool has_reload_token(const std::string &video_id) { return !reload_token(video_id).empty(); }

void set_visitor_data(std::string visitor) {
    std::lock_guard<std::mutex> lock(g_visitor_mutex);
    g_visitor = std::move(visitor);
}

void drop_visitor_data(const std::string &visitor) {
    std::lock_guard<std::mutex> lock(g_visitor_mutex);
    if (g_visitor == visitor) g_visitor.clear();
}

bool parse_player_response(std::string_view json, const PlayerClient &client, StreamInfo &out, std::string &err,
                           Want want) {
    const std::string name = client.name;
    JsonDoc doc;
    std::string e;
    if (!JsonDoc::parse(json, doc, e)) {
        err = name + ": bad JSON: " + e;
        return false;
    }
    Json root = doc.root();
    Json play = root["playabilityStatus"];
    if (play["status"].str() != "OK") {
        err = name + ": " + (play["status"].is_string() ? play["status"].string() : "no playabilityStatus");
        if (!play["reason"].str().empty()) err += ": " + play["reason"].string();
        return false;
    }
    Json sd = root["streamingData"], fmt;
    const std::span<const int> itags = want == Want::Aac ? std::span<const int>(kAacItags) : std::span<const int>(kItags);
    for (int itag : itags) {
        for (Json f : sd["adaptiveFormats"].items())
            if (f["itag"].i64() == itag) {
                fmt = f;
                break;
            }
        if (!fmt.is_null()) break;
    }
    if (fmt.is_null()) {
        err = name + (want == Want::Aac ? ": no AAC audio format" : ": no Opus or AAC audio format");
        return false;
    }
    StreamInfo si;
    si.video_id = root["videoDetails"]["videoId"].string();
    si.client = name;
    si.itag = int(fmt["itag"].i64());
    si.mime = fmt["mimeType"].string();
    si.content_length = fmt["contentLength"].i64();
    si.duration_ms = fmt["approxDurationMs"].i64();
    si.last_modified = fmt["lastModified"].i64();
    si.init_end = fmt["initRange"]["end"].i64();
    si.index_start = fmt["indexRange"]["start"].i64();
    si.index_end = fmt["indexRange"]["end"].i64();
    si.url = fmt["url"].string();
    si.sabr_url = sd["serverAbrStreamingUrl"].string();
    si.ustreamer_config = root["playerConfig"].find("videoPlaybackUstreamerConfig").string();
    si.user_agent = client.user_agent;
    si.client_version = client.version;
    si.client_id = client.id;
    si.loudness_db = fmt["loudnessDb"].num(root["playerConfig"]["audioConfig"]["loudnessDb"].num(0));
    if (!si.url.empty() && (si.content_length <= 0 || si.index_end <= 0)) {
        log_warn("resolve: " + name + " itag " + std::to_string(si.itag) + " has a url but no ranges; not DASH");
        si.url.clear();
    }
    if (si.sabr_url.empty() || si.ustreamer_config.empty() || si.last_modified <= 0) {
        si.sabr_url.clear();
        si.ustreamer_config.clear();
    }
    if (want == Want::Aac && si.url.empty()) {
        err = name + ": itag 140 has no direct url";
        return false;
    }
    if (si.url.empty() && si.sabr_url.empty()) {
        err = name + ": itag " + std::to_string(si.itag) + " has neither a direct url nor SABR";
        return false;
    }
    out = std::move(si);
    return true;
}

bool resolve_client(const std::string &video_id, const PlayerClient &c, StreamInfo &out, std::string &err,
                    bool *net_error, Want want) {
    Http http;
    const std::string visitor = visitor_data(http);
    HttpRequest req;
    req.method = "POST";
    req.url = "https://www.youtube.com/youtubei/v1/player?prettyPrint=false";
    req.headers = {{"Content-Type", "application/json"},
                   {"User-Agent", c.user_agent},
                   {"X-YouTube-Client-Name", std::to_string(c.id)},
                   {"X-YouTube-Client-Version", c.version},
                   {"Origin", "https://www.youtube.com"}};
    if (!visitor.empty()) req.headers.emplace_back("X-Goog-Visitor-Id", visitor);
    req.body = player_body(c, video_id, visitor, want == Want::Play ? reload_token(video_id) : "");
    HttpResponse r = http.send(req);
    StreamInfo si;
    if (net_error) *net_error = !r.error.empty();
    if (!r.error.empty()) {
        err = std::string(c.name) + ": " + r.error;
    } else if (r.status != 200) {
        err = std::string(c.name) + ": http " + std::to_string(r.status);
    } else if (parse_player_response(r.body, c, si, err, want)) {
        if (si.video_id.empty()) si.video_id = video_id;
        if (si.video_id == video_id) {
            si.visitor = visitor;
            out = std::move(si);
            return true;
        }
        err = std::string(c.name) + ": answered for " + si.video_id;
    }
    return false;
}

bool resolve(const std::string &video_id, StreamInfo &out, std::string &err, Want want) {
    struct Once {   // the token is good for one round of clients
        const std::string &id;
        bool play;
        ~Once() { if (play && has_reload_token(id)) set_reload_token("", ""); }
    } once{video_id, want == Want::Play};
    // A network that drops for a moment (a car between cells, 2026-11-16: "Could not resolve
    // host" from all three clients at once) is waited out rather than failing the track.
    // ponytail: the waits cannot be cancelled, so a skip during them waits too (at most ~14 s
    // of waits, and no retry once 10 s have gone).
    static const int kWaitS[] = {2, 4, 8};
    const auto t0 = std::chrono::steady_clock::now();
    std::string errs;
    for (int attempt = 0;; ++attempt) {
        StreamInfo sabr;
        bool net_down = false;
        for (const PlayerClient &c : player_clients()) {
            StreamInfo si;
            std::string e;
            if (resolve_client(video_id, c, si, e, &net_down, want)) {
                if (!si.url.empty()) {
                    out = std::move(si);
                    return true;
                }
                if (sabr.sabr_url.empty()) sabr = std::move(si);
                continue;
            }
            log_info("resolve " + video_id + ": " + e + " (" + c.version + ")");
            errs += (errs.empty() ? "" : "; ") + e;
            if (net_down) break;   // the same host for every client: the next would fail the same way
        }
        if (!sabr.sabr_url.empty()) {
            out = std::move(sabr);
            return true;
        }
        // A slow failure (a 30 s connect timeout) is not retried: the open would block too long.
        if (!net_down || attempt >= int(std::size(kWaitS)) ||
            std::chrono::steady_clock::now() - t0 > std::chrono::seconds(10))
            break;
        log_info("resolve " + video_id + ": no network, again in " + std::to_string(kWaitS[attempt]) + " s");
        std::this_thread::sleep_for(std::chrono::seconds(kWaitS[attempt]));
        errs.clear();
    }
    err = "resolve " + video_id + ": " + errs;
    return false;
}

}  // namespace bbm
