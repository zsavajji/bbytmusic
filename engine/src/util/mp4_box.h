// Reading MP4 boxes out of untrusted bytes: a bounds-checked big-endian reader and a box walk.
#pragma once
#include <cstddef>
#include <cstdint>
#include <span>

namespace bbm {

constexpr uint32_t mp4_type(const char (&s)[5]) {
    return uint32_t(uint8_t(s[0])) << 24 | uint32_t(uint8_t(s[1])) << 16 | uint32_t(uint8_t(s[2])) << 8 | uint8_t(s[3]);
}

// Reads past the end give 0 and leave ok false.
struct BeReader {
    std::span<const uint8_t> d;
    size_t pos = 0;
    bool ok = true;
    explicit BeReader(std::span<const uint8_t> bytes) : d(bytes) {}
    uint64_t u(int n) {
        if (!ok || d.size() - pos < size_t(n)) { ok = false; return 0; }
        uint64_t v = 0;
        for (int i = 0; i < n; i++) v = v << 8 | d[pos++];
        return v;
    }
    void skip(size_t n) {
        if (!ok || d.size() - pos < n) ok = false;
        else pos += n;
    }
    std::span<const uint8_t> rest() const { return ok ? d.subspan(pos) : std::span<const uint8_t>(); }
};

struct Mp4Box {
    uint32_t type = 0;
    std::span<const uint8_t> body;
};

// The box at `pos`, whole, and pos past it; false if it does not fit (64-bit and to-the-end sizes included:
// no box that is read here has one).
inline bool mp4_next(std::span<const uint8_t> d, size_t &pos, Mp4Box &b) {
    if (pos > d.size()) return false;
    BeReader r(d.subspan(pos));
    const uint64_t size = r.u(4);
    b.type = uint32_t(r.u(4));
    if (!r.ok || size < 8 || size > d.size() - pos) return false;
    b.body = d.subspan(pos + 8, size_t(size) - 8);
    pos += size_t(size);
    return true;
}

// The first child of that type; an empty body if there is none.
inline std::span<const uint8_t> mp4_child(std::span<const uint8_t> d, uint32_t type) {
    Mp4Box b;
    for (size_t pos = 0; mp4_next(d, pos, b);)
        if (b.type == type) return b.body;
    return {};
}

inline bool is_mp4(std::span<const uint8_t> head) {
    BeReader r(head);
    r.u(4);
    return r.u(4) == mp4_type("ftyp");
}

}  // namespace bbm
