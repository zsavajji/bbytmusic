#include "media/m4a_tags.h"

#include <cstring>

namespace bbm {
namespace {

uint64_t get_be(const uint8_t *p, int n) {
    uint64_t v = 0;
    for (int i = 0; i < n; i++) v = v << 8 | p[i];
    return v;
}

void put_be(uint8_t *p, int n, uint64_t v) {
    for (int i = n - 1; i >= 0; i--, v >>= 8) p[i] = uint8_t(v);
}

uint32_t fourcc(const char *s) { return uint32_t(get_be(reinterpret_cast<const uint8_t *>(s), 4)); }

std::string type_name(uint32_t t) {
    std::string s(4, '?');
    for (int i = 0; i < 4; i++)
        if (uint8_t c = uint8_t(t >> (24 - 8 * i)); c >= 0x20 && c < 0x7f) s[size_t(i)] = char(c);
    return s;
}

struct Box {
    uint32_t type = 0;
    size_t start = 0, body = 0, end = 0;   // in the buffer it was read from
};

// The box at `pos`, which must end by `limit`: 32-bit or 64-bit size; 0 means "to the limit", which
// only a file's last box may say (`top`).
bool read_box(const std::vector<uint8_t> &d, size_t pos, size_t limit, bool top, Box &b, std::string &err) {
    if (limit - pos < 8) {
        err = "m4a: a box header cut short at " + std::to_string(pos);
        return false;
    }
    uint64_t size = get_be(&d[pos], 4);
    size_t head = 8;
    b.type = uint32_t(get_be(&d[pos + 4], 4));
    if (size == 1) {
        if (limit - pos < 16) {
            err = "m4a: a 64-bit box header cut short at " + std::to_string(pos);
            return false;
        }
        size = get_be(&d[pos + 8], 8);
        head = 16;
    } else if (size == 0 && top) {
        size = limit - pos;
    }
    if (size < head || size > limit - pos) {
        err = "m4a: " + type_name(b.type) + " at " + std::to_string(pos) + " has size " + std::to_string(size) +
              ", room for " + std::to_string(limit - pos);
        return false;
    }
    b.start = pos;
    b.body = pos + head;
    b.end = pos + size_t(size);
    return true;
}

// The boxes in [from, to), every one of them inside it; `top`: the file's own.
bool children(const std::vector<uint8_t> &d, size_t from, size_t to, std::vector<Box> &out, std::string &err, bool top = false) {
    out.clear();
    for (size_t pos = from; pos < to;) {
        Box b;
        if (!read_box(d, pos, to, top, b, err)) return false;
        out.push_back(b);
        pos = b.end;
    }
    return true;
}

// A full box's version (0 or 1) when its body holds `n0` (version 0) or `n1` (version 1) bytes past
// the version and flags; -1 with err otherwise.
int full_version(const std::vector<uint8_t> &d, const Box &b, size_t n0, size_t n1, std::string &err) {
    const size_t have = b.end - b.body;
    const int v = have >= 4 ? d[b.body] : -1;
    if (v < 0 || v > 1 || have - 4 < (v ? n1 : n0)) {
        err = "m4a: " + type_name(b.type) + " at " + std::to_string(b.start) + " is short or of an unknown version";
        return -1;
    }
    return v;
}

// mvhd's and mdhd's timescale: after creation and modification times, 32-bit in v0, 64-bit in v1.
bool timescale(const std::vector<uint8_t> &d, const Box &b, uint32_t &scale, std::string &err) {
    const int v = full_version(d, b, 16, 28, err);
    if (v < 0) return false;
    scale = uint32_t(get_be(&d[b.body + 4 + (v ? 16 : 8)], 4));
    if (scale == 0) {
        err = "m4a: " + type_name(b.type) + " has a timescale of 0";
        return false;
    }
    return true;
}

// `ms` in `scale` units into the duration field at `off0` (v0, 32-bit, saturated) or `off1` (v1,
// 64-bit) past the version and flags.
bool put_duration(std::vector<uint8_t> &d, const Box &b, size_t off0, size_t off1, uint32_t scale, int64_t ms,
                  std::string &err) {
    const int v = full_version(d, b, off0 + 4, off1 + 8, err);
    if (v < 0) return false;
    const uint64_t s = uint64_t(ms) / 1000, r = uint64_t(ms) % 1000;
    uint64_t units = s > UINT64_MAX / scale ? UINT64_MAX : s * scale + r * scale / 1000;
    if (!v && units > 0xFFFFFFFFu) units = 0xFFFFFFFFu;
    put_be(&d[b.body + 4 + (v ? off1 : off0)], v ? 8 : 4, units);
    return true;
}

// The durations of moov's boxes, in place in `m` (moov's body); `kids` are its children.
bool set_durations(std::vector<uint8_t> &m, const std::vector<Box> &kids, int64_t ms, std::string &err) {
    const Box *mvhd = nullptr;
    for (const Box &b : kids)
        if (b.type == fourcc("mvhd")) mvhd = &b;
    if (!mvhd) {
        err = "m4a: no mvhd in moov";
        return false;
    }
    uint32_t movie = 0;
    if (!timescale(m, *mvhd, movie, err)) return false;
    if (ms <= 0) return true;
    if (!put_duration(m, *mvhd, 12, 20, movie, ms, err)) return false;
    std::vector<Box> in, in2;
    for (const Box &b : kids) {
        if (b.type == fourcc("mvex")) {
            if (!children(m, b.body, b.end, in, err)) return false;
            for (const Box &c : in)
                if (c.type == fourcc("mehd") && !put_duration(m, c, 0, 0, movie, ms, err)) return false;
        }
        if (b.type != fourcc("trak")) continue;
        if (!children(m, b.body, b.end, in, err)) return false;
        for (const Box &c : in) {
            if (c.type == fourcc("tkhd") && !put_duration(m, c, 16, 24, movie, ms, err)) return false;
            if (c.type != fourcc("mdia")) continue;
            if (!children(m, c.body, c.end, in2, err)) return false;
            for (const Box &e : in2) {
                uint32_t scale = 0;
                if (e.type == fourcc("mdhd") && (!timescale(m, e, scale, err) || !put_duration(m, e, 12, 20, scale, ms, err)))
                    return false;
            }
        }
    }
    return true;
}

void put32(std::vector<uint8_t> &o, uint32_t v) {
    uint8_t b[4];
    put_be(b, 4, v);
    o.insert(o.end(), b, b + 4);
}

std::vector<uint8_t> box(const char *type, const std::vector<uint8_t> &body) {
    std::vector<uint8_t> b;
    put32(b, uint32_t(8 + body.size()));
    b.insert(b.end(), type, type + 4);
    b.insert(b.end(), body.begin(), body.end());
    return b;
}

void add_item(std::vector<uint8_t> &ilst, const char *type, uint32_t kind, const uint8_t *p, size_t n) {
    std::vector<uint8_t> data;
    put32(data, kind);   // version 0 and the well-known type: 0 binary, 1 UTF-8, 13 JPEG
    put32(data, 0);      // locale
    data.insert(data.end(), p, p + n);
    const std::vector<uint8_t> item = box(type, box("data", data));
    ilst.insert(ilst.end(), item.begin(), item.end());
}

void add_text(std::vector<uint8_t> &ilst, const char *type, const std::string &s) {
    if (!s.empty()) add_item(ilst, type, 1, reinterpret_cast<const uint8_t *>(s.data()), s.size());
}

// udta/meta/hdlr(mdir, appl)/ilst, as iTunes and ffmpeg write it.
std::vector<uint8_t> udta(const M4aTags &t) {
    std::vector<uint8_t> ilst;
    add_text(ilst, "\xA9nam", t.title);
    add_text(ilst, "\xA9" "ART", t.artist);
    add_text(ilst, "\xA9" "alb", t.album);
    add_text(ilst, "aART", t.album_artist);
    if (t.track > 0) {
        uint8_t n[8] = {};
        put_be(n + 2, 2, uint64_t(t.track) & 0xFFFF);
        put_be(n + 4, 2, uint64_t(t.tracks > 0 ? t.tracks : 0) & 0xFFFF);
        add_item(ilst, "trkn", 0, n, sizeof n);
    }
    if (!t.cover_jpeg.empty()) add_item(ilst, "covr", 13, t.cover_jpeg.data(), t.cover_jpeg.size());
    std::vector<uint8_t> hdlr(25, 0);   // version/flags, pre_defined, the type, 12 reserved, an empty name
    std::memcpy(&hdlr[8], "mdirappl", 8);
    std::vector<uint8_t> meta(4, 0);    // version/flags
    for (const std::vector<uint8_t> &b : {box("hdlr", hdlr), box("ilst", ilst)}) meta.insert(meta.end(), b.begin(), b.end());
    return box("udta", box("meta", meta));
}

}  // namespace

bool tag_m4a(const std::vector<uint8_t> &in, const M4aTags &t, std::vector<uint8_t> &out, std::string &err) {
    if (t.cover_jpeg.size() > (size_t(64) << 20)) {
        err = "m4a: the cover is over 64 MiB";
        return false;
    }
    std::vector<Box> top;
    if (!children(in, 0, in.size(), top, err, true)) return false;
    if (top.empty() || top[0].type != fourcc("ftyp")) {
        err = "m4a: does not start with ftyp";
        return false;
    }
    const Box *moov = nullptr;
    for (const Box &b : top)
        if (b.type == fourcc("moov")) {
            moov = &b;
            break;
        }
    if (!moov) {
        err = "m4a: no moov";
        return false;
    }
    if (moov->end - moov->start > 0xFFFFFFFFu) {
        err = "m4a: moov is over 4 GiB";
        return false;
    }
    std::vector<uint8_t> m(in.begin() + std::ptrdiff_t(moov->body), in.begin() + std::ptrdiff_t(moov->end));
    std::vector<Box> kids;
    if (!children(m, 0, m.size(), kids, err) || !set_durations(m, kids, t.duration_ms, err)) return false;

    std::vector<uint8_t> body;
    for (const Box &b : kids)
        if (b.type != fourcc("udta")) body.insert(body.end(), m.begin() + std::ptrdiff_t(b.start), m.begin() + std::ptrdiff_t(b.end));
    const std::vector<uint8_t> u = udta(t);
    body.insert(body.end(), u.begin(), u.end());
    if (body.size() > 0xFFFFFFFFu - 8) {
        err = "m4a: the new moov is over 4 GiB";
        return false;
    }
    out.clear();
    out.reserve(in.size() - (moov->end - moov->start) + 8 + body.size());
    out.insert(out.end(), in.begin(), in.begin() + std::ptrdiff_t(moov->start));
    const std::vector<uint8_t> nm = box("moov", body);
    out.insert(out.end(), nm.begin(), nm.end());
    out.insert(out.end(), in.begin() + std::ptrdiff_t(moov->end), in.end());
    return true;
}

}  // namespace bbm
