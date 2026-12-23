// AAC in MP4: the demuxer and the resampler on their own, then the whole chain over a 440 Hz tone:
//   ffmpeg -f lavfi -i sine=frequency=440:sample_rate=44100:duration=12 -ac 2 -c:a aac -b:a 64k -use_editlist 1
//     -movflags +dash+global_sidx+default_base_moof+delay_moov -frag_duration 2000000 tone_dash_12s.m4a
#include "check.h"
#include "media/mp4_demux.h"
#include "media/resampler.h"

#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iterator>

using namespace bbm;

static std::vector<uint8_t> file() {
    std::ifstream f(BBM_FIXTURES "/media/tone_dash_12s.m4a", std::ios::binary);
    return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

static void demux(size_t chunk) {
    const std::vector<uint8_t> d = file();
    Mp4Demuxer m;
    std::string err;
    CHECK(m.begin(d, err));
    CHECK_EQ(m.timescale(), 44100);
    CHECK_EQ(m.config().size() >= 2, true);
    int n = 0;
    int64_t want = -1024;   // ffmpeg's lead-in: one frame
    for (size_t at = 0; at < d.size(); at += chunk) {
        CHECK(m.feed(std::span(d).subspan(at, std::min(chunk, d.size() - at)), err));
        Packet p;
        int64_t pts;
        while (m.next(p, pts)) {
            CHECK_EQ(pts, want);
            CHECK(p.size > 0);
            want += 1024;
            n++;
        }
    }
    CHECK_EQ(m.error(), "");
    CHECK(n >= 517 && n <= 519);   // 12 s of 1024-sample frames, and the lead-in
}

static void broken() {
    std::vector<uint8_t> d = file();
    Mp4Demuxer m;
    std::string err;
    CHECK(!m.begin(std::span(d).first(100), err));
    CHECK(m.begin(d, err));
    // a frame size that runs past the mdat
    for (size_t i = 0; i + 4 < d.size(); i++)
        if (std::string(d.begin() + long(i), d.begin() + long(i) + 4) == "trun") {
            d[i + 16] = 0x7f;
            break;
        }
    CHECK(m.feed(d, err));
    Packet p;
    int64_t pts;
    while (m.next(p, pts)) {}
    CHECK(m.error() != "");
}

// A tone at `hz` through the resampler, in uneven chunks: aligned with the same tone made at 48 kHz.
static void resample(int rate, double hz) {
    std::vector<float> in;
    for (int i = 0; i < rate; i++)
        for (int c = 0; c < 2; c++) in.push_back(float(0.5 * std::sin(2 * M_PI * hz * i / rate) * (c ? 1 : -1)));
    Resampler r;
    std::string err;
    CHECK(r.init(rate, err));
    std::vector<int16_t> out;
    for (size_t at = 0, n = 1; at < size_t(rate); at += n, n = n * 7 % 1500 + 1) {
        n = std::min(n, size_t(rate) - at);
        r.process(&in[at * 2], n, out);
    }
    CHECK(out.size() / 2 > 47900 && out.size() / 2 <= 48000);
    double noise = 0, signal = 0;
    for (size_t i = 200; i < out.size() / 2 - 200; i++)
        for (int c = 0; c < 2; c++) {
            const double want = 16384 * std::sin(2 * M_PI * hz * double(i) / 48000) * (c ? 1 : -1);
            signal += want * want;
            noise += (out[i * 2 + size_t(c)] - want) * (out[i * 2 + size_t(c)] - want);
        }
    const double db = 10 * std::log10(signal / noise);
    std::printf("%d Hz, a %.0f Hz tone: %.0f dB\n", rate, hz, db);
    CHECK(db > 70);
}

int main() {
    demux(1 << 20);
    demux(1000);
    broken();
    resample(44100, 440);
    resample(44100, 15000);
    resample(44100, 18000);
    resample(32000, 1000);
    resample(48000, 1000);
    Resampler r;
    std::string err;
    CHECK(!r.init(96000, err));
    CHECK(!r.init(0, err));
    return check_done();
}
