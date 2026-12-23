// A song's AAC (itag 140) from YouTube, by its url and by SABR: the same bytes, and all of it decodes.
#include "check.h"
#include "player/decode_chain.h"
#include "stream/dash_source.h"
#include "stream/resolve.h"
#include "stream/sabr_source.h"

#include <chrono>
#include <cstdlib>

using namespace bbm;

int main() {
    std::string err;
    StreamInfo info;
    bool ok = resolve("dQw4w9WgXcQ", info, err, Want::Aac);
    CHECK(ok);
    if (!ok) std::fprintf(stderr, "%s\n", err.c_str());
    if (!ok) return check_done();
    CHECK_EQ(info.itag, 140);
    DashSource dash(info);
    CHECK(dash.open(err));
    if (!dash.segment_count()) std::fprintf(stderr, "%s\n", err.c_str());
    if (!dash.segment_count()) return check_done();
    SabrSource sabr(info);
    ok = sabr.open(err);
    CHECK(ok);
    if (!ok) std::fprintf(stderr, "sabr: %s\n", err.c_str());
    CHECK(sabr.init() == dash.init());
    CHECK_EQ(sabr.segment_count(), dash.segment_count());
    DecodeChain chain;
    CHECK(chain.begin(dash.init(), 0, 0, err));
    size_t frames = 0, bytes = dash.init().size();
    double took = 0;
    for (int i = 0; i < dash.segment_count(); i++) {
        Segment a, b;
        ok = dash.read(i, a, err);
        CHECK(ok);
        if (!ok) std::fprintf(stderr, "%s\n", err.c_str());
        if (!ok) break;
        if (i < 3) {
            CHECK(sabr.read(i, b, err));
            CHECK(a.bytes == b.bytes);
        }
        bytes += a.bytes.size();
        const auto t = std::chrono::steady_clock::now();
        CHECK(chain.feed(a.bytes, err));
        std::vector<int16_t> pcm;
        DecodeChain::Result r;
        while ((r = chain.next(pcm, err)) == DecodeChain::Frames) frames += pcm.size() / 2;
        CHECK(r == DecodeChain::NeedData);
        took += std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count();
    }
    CHECK_EQ(int64_t(bytes), info.content_length);
    CHECK(std::llabs(int64_t(frames) / 48 - info.duration_ms) < 100);
    std::printf("%d segments, %zu bytes, %.1f s of audio (the answer says %.1f), decoded in %.2f s\n", dash.segment_count(),
                bytes, double(frames) / 48000, double(info.duration_ms) / 1000, took);
    return check_done();
}
