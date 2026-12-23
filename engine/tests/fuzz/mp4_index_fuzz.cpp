// parse_mp4_index over any bytes: no crash, and what it accepts lies inside the file, in order.
#include "fuzz.h"
#include "stream/webm_index.h"

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    bbm::WebmIndex idx;
    std::string err;
    const int64_t length = 1 << 20;
    if (!bbm::parse_mp4_index({data, size}, length, 0, idx, err)) return 0;
    int64_t end = 0;
    for (const bbm::SegmentRange &s : idx.segments) {
        if (s.offset < end || s.size <= 0 || s.offset + s.size > length || s.duration_ms < 0) __builtin_trap();
        end = s.offset + s.size;
    }
    return 0;
}
