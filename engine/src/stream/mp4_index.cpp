#include <algorithm>

#include "stream/webm_index.h"
#include "util/mp4_box.h"

namespace bbm {

bool parse_mp4_index(std::span<const uint8_t> head, int64_t content_length, int64_t fallback_duration_ms,
                     WebmIndex &out, std::string &err) {
    out = {};
    if (content_length <= 0) {
        err = "mp4: no content length";
        return false;
    }
    Mp4Box b;
    size_t pos = 0;
    bool found = false;
    while (!found && mp4_next(head, pos, b)) found = b.type == mp4_type("sidx");
    if (!found) {
        err = "mp4: no sidx in the head";
        return false;
    }
    BeReader r(b.body);
    const uint64_t version = r.u(1);
    r.skip(3 + 4);   // flags, reference_ID
    const uint64_t scale = r.u(4);
    r.skip(version ? 8 : 4);   // the earliest time: 0 for a whole file
    const uint64_t first = r.u(version ? 8 : 4);
    r.skip(2);
    const uint64_t count = r.u(2);
    if (!r.ok || version > 1 || scale == 0 || count == 0 || first > uint64_t(content_length)) {
        err = "mp4: malformed sidx";
        return false;
    }
    uint64_t offset = pos + first, ticks = 0;
    for (uint64_t i = 0; i < count; i++) {
        const uint64_t ref = r.u(4), dur = r.u(4);
        r.skip(4);
        const uint64_t size = ref & 0x7fffffff;
        if (!r.ok || ref >> 31 || size == 0 || offset + size > uint64_t(content_length)) {   // the top bit: an index of indexes
            err = "mp4: bad sidx entry " + std::to_string(i);
            return false;
        }
        const int64_t ms = int64_t(ticks * 1000 / scale);   // count and dur are 16 and 32 bits: no overflow
        ticks += dur;
        out.segments.push_back({ms, int64_t(ticks * 1000 / scale) - ms, int64_t(offset), int64_t(size)});
        offset += size;
    }
    out.duration_ms = ticks ? int64_t(ticks * 1000 / scale) : fallback_duration_ms;
    out.duration_ms = std::max(out.duration_ms, out.segments.back().start_ms);
    return true;
}

bool parse_index(std::span<const uint8_t> head, int64_t content_length, int64_t fallback_duration_ms, WebmIndex &out,
                 std::string &err) {
    return (is_mp4(head) ? parse_mp4_index : parse_webm_index)(head, content_length, fallback_duration_ms, out, err);
}

}  // namespace bbm
