#include "stream/fallback_source.h"

#include <algorithm>
#include <chrono>
#include <utility>

#include "util/log.h"

namespace bbm {

namespace {
std::atomic<int64_t> g_switched_s{0};   // steady_clock seconds of the last switch to SABR; 0 = never
int64_t now_s() {
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now().time_since_epoch())
        .count();
}
}  // namespace

FallbackSource::FallbackSource(const StreamInfo &info, HttpSend dash_send, HttpSend sabr_send)
    : what_(describe(info)), dash_(info, std::move(dash_send)), sabr_(info, std::move(sabr_send)) {}

std::string FallbackSource::describe(const StreamInfo &info) {
    const size_t at = info.url.find("//");
    const std::string host = at == std::string::npos ? "?" : info.url.substr(at + 2, info.url.find_first_of("/?", at + 2) - at - 2);
    size_t ip = info.url.find("&ip=");
    if (ip == std::string::npos) ip = info.url.find("?ip=");
    std::string family = "no ip";   // never the address itself: users send their logs
    if (ip != std::string::npos) {
        const std::string v = info.url.substr(ip + 4, info.url.find('&', ip + 4) - ip - 4);
        family = v.find(':') != std::string::npos || v.find("%3A") != std::string::npos || v.find("%3a") != std::string::npos ? "ipv6" : "ipv4";
    }
    return info.client + ", " + host + ", " + family;
}

bool FallbackSource::to_sabr(std::string &err) {
    log_warn("stream: " + err + ": the url is refused (" + what_ + "), trying SABR");
    const int segments = dash_.segment_count();   // 0 when the refusal came at open
    std::string e;
    if (!sabr_.open(e)) {
        err += "; " + e;
        return false;
    }
    if (segments != 0 && sabr_.segment_count() != segments) {
        err = "stream: SABR has " + std::to_string(sabr_.segment_count()) + " segments, the url had " +
              std::to_string(segments);
        return false;
    }
    err.clear();
    on_sabr_ = true;
    g_switched_s = std::max<int64_t>(1, now_s());
    return true;
}

bool FallbackSource::open(std::string &err) {
    if (on_sabr_) return sabr_.open(err);
    if (dash_.open(err)) return true;
    if (!dash_.refused()) return false;   // any other failure, a cancel too, is no reason to switch
    return to_sabr(err);
}

bool FallbackSource::read(int index, Segment &out, std::string &err) {
    if (!on_sabr_) {
        if (dash_.read(index, out, err)) return true;
        if (!dash_.refused() || !to_sabr(err)) return false;
    }
    return sabr_.read(index, out, err);
}

void FallbackSource::cancel() {
    dash_.cancel();
    sabr_.cancel();
}

bool urls_refused() {
    const int64_t t = g_switched_s;
    return t != 0 && now_s() - t < 3600;
}

}  // namespace bbm
