// tag_m4a: the file is the input; byte 0 picks the tags (a duration, a cover, a track number).
#include <cstdint>
#include <string>
#include <vector>

#include "fuzz.h"
#include "media/m4a_tags.h"

using namespace bbm;

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    if (size < 1) return 0;
    M4aTags t;
    t.title = "T";
    t.artist = "A";
    if (data[0] & 1) t.duration_ms = int64_t(data[0]) * 100000;
    if (data[0] & 2) t.cover_jpeg.assign(64, 0xff);
    if (data[0] & 4) t.track = 3, t.tracks = 12;
    const std::vector<uint8_t> in(data + 1, data + size);
    std::vector<uint8_t> out;
    std::string err;
    if (!tag_m4a(in, t, out, err)) {
        FUZZ_ASSERT(!err.empty());
        return 0;
    }
    FUZZ_ASSERT(out.size() >= 8);
    return 0;
}
