// tag_m4a() on a fragmented AAC file like YouTube's itag 140. Fixture: tests/fixtures/media/sine_frag_2s.m4a,
//   ffmpeg -f lavfi -i "sine=f=440:d=2" -c:a aac -b:a 32k
//     -movflags +frag_keyframe+empty_moov+default_base_moof+global_sidx+skip_trailer -frag_duration 500000 sine_frag_2s.m4a
// (empty_moov: every duration 0, as YouTube's are wrong; tfhd default-base-is-moof; a sidx; no mfra).
// Set BBM_M4A_OUT to a path to keep the tagged fixture there, for ffprobe.
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "check.h"
#include "m4a_reader.h"
#include "media/m4a_tags.h"

using namespace bbm;
using namespace m4a_test;

namespace {

std::vector<uint8_t> read_file(const std::string &p) {
    std::ifstream f(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

void put(std::vector<uint8_t> &o, uint64_t v, int n) {
    for (int i = n - 1; i >= 0; i--) o.push_back(i < 8 ? uint8_t(v >> (8 * i)) : 0);   // wider: zero padding
}

std::vector<uint8_t> box(const char *type, const std::vector<uint8_t> &body) {
    std::vector<uint8_t> b;
    put(b, 8 + body.size(), 4);
    b.insert(b.end(), type, type + 4);
    b.insert(b.end(), body.begin(), body.end());
    return b;
}

std::vector<uint8_t> cat(std::initializer_list<std::vector<uint8_t>> parts) {
    std::vector<uint8_t> o;
    for (const auto &p : parts) o.insert(o.end(), p.begin(), p.end());
    return o;
}

// A full box: version, zero flags, then `fields` of the given widths.
std::vector<uint8_t> full(const char *type, int version, std::initializer_list<std::pair<uint64_t, int>> fields) {
    std::vector<uint8_t> b;
    put(b, uint64_t(version) << 24, 4);
    for (auto [v, n] : fields) put(b, v, n);
    return box(type, b);
}

// ftyp, moov (version-1 mvhd/tkhd/mdhd/mehd, an old udta), mdat: the cases the fixture lacks.
std::vector<uint8_t> synthetic_v1() {
    const auto mvhd = full("mvhd", 1, {{0, 8}, {0, 8}, {1000, 4}, {0, 8}, {0, 80}});
    const auto tkhd = full("tkhd", 1, {{0, 8}, {0, 8}, {1, 4}, {0, 4}, {0, 8}, {0, 60}});
    const auto mdhd = full("mdhd", 1, {{0, 8}, {0, 8}, {48000, 4}, {0, 8}, {0, 4}});
    const auto mehd = full("mehd", 1, {{0, 8}});
    return cat({box("ftyp", {'M', '4', 'A', ' ', 0, 0, 0, 0}),
                box("moov", cat({mvhd, box("udta", {1, 2, 3}), box("mvex", mehd), box("trak", cat({tkhd, box("mdia", mdhd)}))})),
                box("mdat", {9, 9, 9})});
}

}  // namespace

int main() {
    const std::vector<uint8_t> in = read_file(std::string(BBM_FIXTURES) + "/media/sine_frag_2s.m4a");
    CHECK(in.size() > 4000);
    size_t in_moov_b = 0, in_moov_e = 0;
    CHECK(find(in, {"moov"}, in_moov_b, in_moov_e));
    size_t sb, se;
    CHECK(find(in, {"sidx"}, sb, se));   // like YouTube's
    CHECK_EQ(duration(in, {"moov", "mvhd"}, 12, 20), uint64_t(0));

    M4aTags t;
    t.title = "Tëst Title";
    t.artist = "Some Artist";
    t.album = "An Album";
    t.album_artist = "The Band";
    t.track = 3;
    t.tracks = 12;
    t.cover_jpeg = {0xFF, 0xD8, 0xFF, 0xE0, 1, 2, 3, 0xFF, 0xD9};
    t.duration_ms = 2000;
    std::vector<uint8_t> out;
    std::string err;
    CHECK(tag_m4a(in, t, out, err));
    CHECK_EQ(err, std::string());
    if (const char *keep = std::getenv("BBM_M4A_OUT")) std::ofstream(keep, std::ios::binary).write(reinterpret_cast<const char *>(out.data()), std::streamsize(out.size()));

    {  // the durations, each in its own timescale
        const uint64_t movie = timescale(out, {"moov", "mvhd"});
        const uint64_t media = timescale(out, {"moov", "trak", "mdia", "mdhd"});
        CHECK(movie > 0);
        CHECK_EQ(media, uint64_t(44100));
        CHECK_EQ(duration(out, {"moov", "mvhd"}, 12, 20), movie * 2);
        CHECK_EQ(duration(out, {"moov", "trak", "tkhd"}, 16, 24), movie * 2);
        CHECK_EQ(duration(out, {"moov", "trak", "mdia", "mdhd"}, 12, 20), uint64_t(88200));
    }
    {  // the tags
        CHECK_EQ(tag(out, "\xA9nam"), t.title);
        CHECK_EQ(tag_type(out, "\xA9nam"), 1);
        CHECK_EQ(tag(out, "\xA9" "ART"), t.artist);
        CHECK_EQ(tag(out, "\xA9" "alb"), t.album);
        CHECK_EQ(tag(out, "aART"), t.album_artist);
        CHECK_EQ(tag(out, "trkn"), std::string("\0\0\0\3\0\14\0\0", 8));
        CHECK_EQ(tag_type(out, "trkn"), 0);
        CHECK_EQ(tag(out, "covr"), std::string(t.cover_jpeg.begin(), t.cover_jpeg.end()));
        CHECK_EQ(tag_type(out, "covr"), 13);
        CHECK_EQ(tag(out, "\xA9too"), std::string());   // the old udta is gone
        size_t b, e;
        CHECK(find(out, {"moov", "udta", "meta", "hdlr"}, b, e));
        CHECK_EQ(std::string(out.begin() + std::ptrdiff_t(b + 8), out.begin() + std::ptrdiff_t(b + 16)), std::string("mdirappl"));
        CHECK(find(out, {"moov", "trak", "mdia", "minf", "stbl", "stsd"}, b, e));   // the rest of moov is kept
        CHECK(find(out, {"moov", "mvex", "trex"}, b, e));
    }
    {  // what is before and after moov is the same bytes
        size_t ob, oe;
        CHECK(find(out, {"moov"}, ob, oe));
        CHECK_EQ(ob - 8, in_moov_b - 8);
        CHECK(std::equal(in.begin(), in.begin() + std::ptrdiff_t(in_moov_b - 8), out.begin()));
        CHECK_EQ(out.size() - oe, in.size() - in_moov_e);
        CHECK(std::equal(in.begin() + std::ptrdiff_t(in_moov_e), in.end(), out.begin() + std::ptrdiff_t(oe)));
    }
    {  // tagging again replaces the tags; no duration leaves the durations; empty tags are left out
        M4aTags t2;
        t2.title = "Again";
        std::vector<uint8_t> out2;
        CHECK(tag_m4a(out, t2, out2, err));
        CHECK_EQ(tag(out2, "\xA9nam"), std::string("Again"));
        CHECK_EQ(tag(out2, "\xA9" "ART"), std::string());
        CHECK_EQ(tag(out2, "trkn"), std::string());
        CHECK_EQ(tag(out2, "covr"), std::string());
        CHECK_EQ(duration(out2, {"moov", "trak", "mdia", "mdhd"}, 12, 20), uint64_t(88200));
    }
    {  // version 1 boxes and mehd, an old udta in the middle of moov
        const std::vector<uint8_t> v1 = synthetic_v1();
        M4aTags t3;
        t3.duration_ms = 61500;
        CHECK(tag_m4a(v1, t3, out, err));
        CHECK_EQ(duration(out, {"moov", "mvhd"}, 12, 20), uint64_t(61500));
        CHECK_EQ(duration(out, {"moov", "trak", "tkhd"}, 16, 24), uint64_t(61500));
        CHECK_EQ(duration(out, {"moov", "trak", "mdia", "mdhd"}, 12, 20), uint64_t(2952000));
        size_t b, e;
        CHECK(find(out, {"moov", "mvex", "mehd"}, b, e));
        CHECK_EQ(be(out, b + 4, 8), uint64_t(61500));
        CHECK(find(out, {"moov", "udta", "meta", "ilst"}, b, e));
        CHECK_EQ(e - b, size_t(0));   // no tags: an empty ilst
        CHECK(find(out, {"mdat"}, b, e));
        CHECK_EQ(be(out, b, 3), uint64_t(0x090909));
    }
    {  // a version 0 field saturates
        M4aTags t4;
        t4.duration_ms = int64_t(1) << 40;
        CHECK(tag_m4a(in, t4, out, err));
        CHECK_EQ(duration(out, {"moov", "mvhd"}, 12, 20), uint64_t(0xFFFFFFFF));
        CHECK_EQ(duration(out, {"moov", "trak", "mdia", "mdhd"}, 12, 20), uint64_t(0xFFFFFFFF));
    }

    // Malformed: false with a reason, never a crash (ASan). A cut at a top-level box boundary past
    // moov is a whole file, and tags.
    {
        std::vector<size_t> ends;
        for (size_t pos = 0; pos + 8 <= in.size();) ends.push_back(pos += size_t(be(in, pos, 4)));
        int wrong = 0;
        for (size_t n = 0; n < 2048 && n < in.size(); n++) {
            const std::vector<uint8_t> cut(in.begin(), in.begin() + std::ptrdiff_t(n));
            const bool whole = n >= in_moov_e && std::find(ends.begin(), ends.end(), n) != ends.end();
            err.clear();
            const bool ok = tag_m4a(cut, t, out, err);
            if (ok != whole || (!ok && err.empty())) wrong++;
        }
        CHECK_EQ(wrong, 0);
    }
    auto fails = [&](std::vector<uint8_t> d) {
        err.clear();
        return !tag_m4a(d, t, out, err) && !err.empty();
    };
    auto with_size = [&](size_t at, uint32_t size) {
        std::vector<uint8_t> d = in;
        for (int i = 0; i < 4; i++) d[at + size_t(i)] = uint8_t(size >> (24 - 8 * i));
        return d;
    };
    const size_t moov_at = in_moov_b - 8, mvhd_at = in_moov_b;
    CHECK(fails(with_size(moov_at, 0x7FFFFFF0)));          // past the end of the file
    CHECK(fails(with_size(mvhd_at, 0x7FFFFFF0)));          // past the end of moov
    for (uint32_t s : {0u, 1u, 7u}) {
        CHECK(fails(with_size(0, s)));                     // ftyp: 0 swallows the file (no moov), 1 and 7 are no size
        CHECK(fails(with_size(moov_at, s == 0 ? 7 : s)));
        CHECK(fails(with_size(mvhd_at, s)));               // 0 is only for a file's last box
    }
    CHECK(fails({}));
    CHECK(fails(box("moov", {})));                         // no ftyp
    CHECK(fails(box("ftyp", {})));                         // no moov
    CHECK(fails(cat({box("ftyp", {}), box("moov", box("trak", {}))})));   // no mvhd
    CHECK(fails(cat({box("ftyp", {}), box("moov", full("mvhd", 0, {{0, 4}, {0, 4}, {0, 4}, {0, 4}}))})));   // timescale 0
    CHECK(fails(cat({box("ftyp", {}), box("moov", full("mvhd", 2, {{0, 96}}))})));   // unknown version
    CHECK(fails(cat({box("ftyp", {}), box("moov", full("mvhd", 0, {{0, 4}, {0, 4}, {1000, 4}}))})));   // short
    {  // every byte of the head flipped: never a crash
        int ok = 0;
        for (size_t i = 0; i < in_moov_e + 200 && i < in.size(); i++) {
            std::vector<uint8_t> d = in;
            d[i] ^= 0xFF;
            ok += tag_m4a(d, t, out, err) ? 1 : 0;
        }
        CHECK(ok > 0);   // most of moov's bytes are not structure
    }
    return check_done();
}
