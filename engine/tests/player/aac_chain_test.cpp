// An AAC track as the player reads it: the index, the chain from the start, and a seek landing where it should.
#include "check.h"
#include "player/decode_chain.h"
#include "stream/webm_index.h"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iterator>

using namespace bbm;

static std::vector<uint8_t> file, head;
static WebmIndex idx;

// The PCM from target_ms on, as a load at that position gives it.
static std::vector<int16_t> play(int64_t target_ms, int64_t &end_ms) {
    DecodeChain c;
    std::string err;
    std::vector<int16_t> out, pcm;
    const int first = idx.segment_at(target_ms);
    CHECK(c.begin(head, first, target_ms, err));
    CHECK_EQ(c.channels(), 2);
    for (size_t i = size_t(first); i < idx.segments.size(); i++) {
        const SegmentRange &s = idx.segments[i];
        CHECK(c.feed({file.begin() + s.offset, file.begin() + s.offset + s.size}, err));
        DecodeChain::Result r;
        while ((r = c.next(pcm, err)) == DecodeChain::Frames) out.insert(out.end(), pcm.begin(), pcm.end());
        CHECK(r == DecodeChain::NeedData);
    }
    end_ms = c.position_ms();
    return out;
}

int main() {
    std::ifstream f(BBM_FIXTURES "/media/tone_dash_12s.m4a", std::ios::binary);
    file.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    std::string err;
    // the head ends with the sidx: where the first segment starts
    CHECK(parse_index(file, int64_t(file.size()), 0, idx, err));
    CHECK_EQ(err, "");
    CHECK(idx.segments.size() >= 5);
    if (idx.segments.empty()) return check_done();
    head.assign(file.begin(), file.begin() + idx.segments[0].offset);
    WebmIndex again;
    CHECK(parse_index(head, int64_t(file.size()), 0, again, err));
    CHECK_EQ(again.segments.size(), idx.segments.size());
    CHECK(idx.duration_ms >= 11900 && idx.duration_ms <= 12100);
    CHECK_EQ(idx.segment_at(0), 0);
    CHECK(!parse_index({head.data(), head.size() - 20}, int64_t(file.size()), 0, again, err));   // a sidx cut short
    CHECK(!parse_index(head, 50000, 0, again, err));                                            // past the file's end

    int64_t end = 0;
    const std::vector<int16_t> whole = play(0, end);
    std::printf("whole: %zu frames, ends at %lld ms\n", whole.size() / 2, (long long)end);
    CHECK(whole.size() / 2 > 575000 && whole.size() / 2 < 578000);   // 12 s, up to one frame of padding
    CHECK(end >= 11980 && end <= 12050);
    int cross = 0;
    for (size_t i = 48000; i < 96000; i++) cross += (whole[i * 2] < 0) != (whole[i * 2 + 2] < 0);
    CHECK(cross >= 878 && cross <= 882);   // one second of 440 Hz: at 48 kHz, not faster

    for (int64_t ms : {int64_t(1), int64_t(3000), idx.segments[2].start_ms, idx.segments[3].start_ms + 5, int64_t(11000)}) {
        int64_t part_end = 0;
        const std::vector<int16_t> part = play(ms, part_end);
        CHECK(std::llabs(part_end - end) <= 1);   // the position it reports is the audio's
        // It starts at ms, or up to a frame (23 ms) later at a segment's start: its first frame only primes the decoder.
        const size_t at = (whole.size() - part.size()) / 2;
        const int64_t late = int64_t(at) - ms * 48;
        CHECK(late >= -48 && late <= 1024 * 48000 / 44100 + 48);
        int worst = 0, peak = 0;   // a resampler started elsewhere is up to one output frame off
        for (size_t i = 2400; i < 20000; i++) {
            worst = std::max(worst, std::abs(part[i * 2] - whole[(at + i) * 2]));
            peak = std::max(peak, std::abs(int(whole[(at + i) * 2])));
        }
        std::printf("seek to %lld ms: off by %d of %d\n", (long long)ms, worst, peak);
        CHECK(peak > 1000 && worst < peak / 12);
    }
    return check_done();
}
