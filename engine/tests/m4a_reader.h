// A tiny MP4 box reader for the tests that check what tag_m4a() wrote. Trusts its input.
#pragma once
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <string>
#include <vector>

namespace m4a_test {

inline uint64_t be(const std::vector<uint8_t> &d, size_t at, int n) {
    uint64_t v = 0;
    for (int i = 0; i < n; i++) v = v << 8 | d[at + size_t(i)];
    return v;
}

// The body [body, end) of the box at `path` ("moov", "trak", ...), the first of each name; false if absent.
// meta is a full box: its children start 4 bytes into it.
inline bool find(const std::vector<uint8_t> &d, std::initializer_list<const char *> path, size_t &body, size_t &end) {
    size_t from = 0, to = d.size();
    for (const char *name : path) {
        bool found = false;
        for (size_t pos = from; pos + 8 <= to;) {
            uint64_t size = be(d, pos, 4);
            size_t head = 8;
            if (size == 1) size = be(d, pos + 8, 8), head = 16;
            if (size == 0) size = to - pos;
            if (size < head || size > to - pos) return false;
            if (std::memcmp(&d[pos + 4], name, 4) == 0) {
                from = pos + head + (std::strcmp(name, "meta") == 0 ? 4 : 0);
                to = pos + size_t(size);
                found = true;
                break;
            }
            pos += size_t(size);
        }
        if (!found) return false;
    }
    body = from;
    end = to;
    return true;
}

// The payload of an ilst item's data box (past its type and locale), or "" if absent.
inline std::string tag(const std::vector<uint8_t> &d, const char *item) {
    size_t b, e;
    if (!find(d, {"moov", "udta", "meta", "ilst", item, "data"}, b, e) || e - b < 8) return "";
    return std::string(d.begin() + std::ptrdiff_t(b + 8), d.begin() + std::ptrdiff_t(e));
}

// The data box's type (1 text, 0 binary, 13 JPEG), or -1.
inline int tag_type(const std::vector<uint8_t> &d, const char *item) {
    size_t b, e;
    if (!find(d, {"moov", "udta", "meta", "ilst", item, "data"}, b, e) || e - b < 8) return -1;
    return int(be(d, b, 4));
}

// A v0 or v1 duration (mvhd/mdhd: offsets 12/20 past version and flags; tkhd: 16/24).
inline uint64_t duration(const std::vector<uint8_t> &d, std::initializer_list<const char *> path, size_t off0, size_t off1) {
    size_t b, e;
    if (!find(d, path, b, e)) return 0;
    const bool v1 = d[b] == 1;
    return be(d, b + 4 + (v1 ? off1 : off0), v1 ? 8 : 4);
}

inline uint64_t timescale(const std::vector<uint8_t> &d, std::initializer_list<const char *> path) {
    size_t b, e;
    if (!find(d, path, b, e)) return 0;
    return be(d, b + 4 + (d[b] == 1 ? 16 : 8), 4);
}

}  // namespace m4a_test
