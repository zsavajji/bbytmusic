#include "stream/dash_source.h"

#include <utility>

#include "stream/resolve.h"
#include "util/log.h"

namespace bbm {

DashSource::DashSource(StreamInfo info, HttpSend send) : info_(std::move(info)), send_(std::move(send)) {}

std::string DashSource::describe(const StreamInfo &info) {
    const size_t at = info.url.find("//");
    const std::string host = at == std::string::npos ? "?" : info.url.substr(at + 2, info.url.find_first_of("/?", at + 2) - at - 2);
    size_t ip = info.url.find("&ip=");
    if (ip == std::string::npos) ip = info.url.find("?ip=");
    std::string family = "no ip";   // never the address itself: users send their logs
    if (ip != std::string::npos) {
        const std::string v = info.url.substr(ip + 4, info.url.find('&', ip + 4) - ip - 4);
        family = v.find(':') != std::string::npos || v.find("%3A") != std::string::npos || v.find("%3a") != std::string::npos ? "ipv6" : "ipv4";
    }
    return info.client + " " + info.client_version + ", " + host + ", " + family;
}

bool DashSource::get(int64_t first, int64_t last, std::vector<uint8_t> &out, std::string &err) {
    HttpRequest req;
    req.url = info_.url;
    req.headers = {{"User-Agent", info_.user_agent},
                   {"Range", "bytes=" + std::to_string(first) + "-" + std::to_string(last)},
                   {"Accept-Encoding", "identity"}};
    req.cancel = &cancelled_;
    HttpResponse r = send_(req);
    refused_ = r.error.empty() && r.status == 403;
    const std::string what = "dash: bytes " + std::to_string(first) + "-" + std::to_string(last) + ": ";
    if (!r.error.empty()) {
        err = what + r.error;
        return false;
    }
    if (r.status != 206 && r.status != 200) {
        err = what + "http " + std::to_string(r.status);
        if (refused_) {
            log_warn("stream: " + err + ": the url is refused (" + describe(info_) + "); another visitor id next");
            drop_visitor_data(info_.visitor);
        }
        return false;
    }
    if (int64_t(r.body.size()) != last - first + 1) {  // a 200 that ignored the Range lands here too
        err = what + "got " + std::to_string(r.body.size()) + " bytes";
        return false;
    }
    out.assign(r.body.begin(), r.body.end());
    return true;
}

bool DashSource::open(std::string &err) {
    cancelled_ = false;
    if (info_.url.empty() || info_.index_end <= 0 || info_.content_length <= info_.index_end) {
        err = "dash: no url or ranges for itag " + std::to_string(info_.itag);
        return false;
    }
    std::vector<uint8_t> head;
    WebmIndex index;
    if (!get(0, info_.index_end, head, err) ||
        !parse_webm_index(head, info_.content_length, info_.duration_ms, index, err))
        return false;
    init_ = std::move(head);
    index_ = std::move(index);
    return true;
}

bool DashSource::read(int index, Segment &out, std::string &err) {
    cancelled_ = false;
    if (index < 0 || index >= segment_count()) {
        err = "dash: no segment " + std::to_string(index);
        return false;
    }
    const SegmentRange &s = index_.segments[size_t(index)];
    std::vector<uint8_t> bytes;
    if (!get(s.offset, s.offset + s.size - 1, bytes, err)) return false;
    out.index = index;
    out.start_ms = s.start_ms;
    out.duration_ms = s.duration_ms;
    out.bytes = std::move(bytes);
    return true;
}

}  // namespace bbm
