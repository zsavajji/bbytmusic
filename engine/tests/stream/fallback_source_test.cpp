// FallbackSource: a direct url that YouTube refuses (403) hands over to the SABR url of the same answer.
#include "check.h"
#include "fake_sabr.h"
#include "stream/fallback_source.h"

#include <string>

using namespace bbm;

struct FakeUrl {                 // byte ranges of the same file the SABR fake serves
    Bytes whole;
    long refuse_from = -1;       // 403 for ranges starting at or past this offset; 0 = all; -1 = none
    long status = 206;           // other than 206: answered for every range
    int requests = 0;
    HttpResponse serve(const HttpRequest &req) {
        requests++;
        std::string range;
        for (auto &[k, v] : req.headers)
            if (k == "Range") range = v;
        HttpResponse r;
        size_t first = std::stoul(range.substr(6)), last = std::stoul(range.substr(range.find('-') + 1));
        r.status = status;
        if (refuse_from >= 0 && long(first) >= refuse_from) r.status = 403;
        if (r.status != 206) return r;
        last = std::min(last, whole.size() - 1);
        r.body.assign(whole.begin() + long(first), whole.begin() + long(last) + 1);
        return r;
    }
    HttpSend sender() {
        return [this](const HttpRequest &r) { return serve(r); };
    }
};

static StreamInfo with_url(const FakeSabr &sabr) {
    StreamInfo si = sabr.info();
    si.url = "https://example.invalid/vp?itag=251";
    si.index_end = int64_t(sabr.file.head.size()) - 1;
    return si;
}

int main() {
    std::string err;
    {
        StreamInfo si;
        si.client = "VISIONOS";
        si.url = "https://rr1---sn-x.googlevideo.com/videoplayback?expire=1&ip=2001%3Adb8%3A%3A1&itag=251";
        CHECK_EQ(FallbackSource::describe(si), "VISIONOS, rr1---sn-x.googlevideo.com, ipv6");
        si.url = "https://rr1---sn-x.googlevideo.com/videoplayback?ip=192.0.2.7";
        CHECK_EQ(FallbackSource::describe(si), "VISIONOS, rr1---sn-x.googlevideo.com, ipv4");
        si.url = "";
        CHECK_EQ(FallbackSource::describe(si), "VISIONOS, ?, no ip");
    }
    {
        FakeSabr sabr;
        CHECK(dynamic_cast<FallbackSource *>(make_source(with_url(sabr)).get()) != nullptr);  // nothing refused yet
        FakeUrl url{sabr.file.whole()};
        url.refuse_from = 0;
        FallbackSource src(with_url(sabr), url.sender(), sabr.sender());
        CHECK(src.open(err));
        CHECK(src.on_sabr());
        CHECK(src.init() == sabr.file.head);
        CHECK_EQ(src.segment_count(), 5);
        for (int i = 0; i < 5; i++) {
            Segment seg;
            CHECK(src.read(i, seg, err));
            CHECK(seg.bytes == sabr.file.clusters[size_t(i)]);
        }
        CHECK(urls_refused());
        CHECK(dynamic_cast<SabrSource *>(make_source(with_url(sabr)).get()) != nullptr);
    }
    {
        FakeSabr sabr;
        FakeUrl url{sabr.file.whole()};
        url.refuse_from = long(sabr.file.head.size());   // the head is served, the clusters are refused
        FallbackSource src(with_url(sabr), url.sender(), sabr.sender());
        CHECK(src.open(err));
        CHECK(!src.on_sabr());
        Segment seg;
        CHECK(src.read(1, seg, err));
        CHECK(src.on_sabr());
        CHECK(seg.bytes == sabr.file.clusters[1]);
        CHECK(src.read(2, seg, err));
        CHECK(seg.bytes == sabr.file.clusters[2]);
    }
    {
        FakeSabr sabr;
        FakeUrl url{sabr.file.whole()};
        url.status = 500;   // not a refusal
        FallbackSource src(with_url(sabr), url.sender(), sabr.sender());
        CHECK(!src.open(err));
        CHECK(!src.on_sabr());
        CHECK(sabr.urls.empty());
    }
    {
        FakeSabr sabr;
        sabr.fail = "http403";
        sabr.fail_rn = 1;
        FakeUrl url{sabr.file.whole()};
        url.refuse_from = 0;
        FallbackSource src(with_url(sabr), url.sender(), sabr.sender());
        CHECK(!src.open(err));
        CHECK(!src.on_sabr());
        CHECK(err.find("dash:") != std::string::npos);
        CHECK(err.find("sabr:") != std::string::npos);
    }
    return check_done();
}
