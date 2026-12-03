// iTunes tags and a duration for an .m4a, in memory. YouTube's AAC (itag 140) is a fragmented MP4:
// its moov says nothing of the length (the stock Music app then shows none) and carries no tags.
// Only moov is rewritten; every offset after it is relative to its moof (default-base-is-moof) or
// to the sidx, so the bytes after moov are copied as they are.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace bbm {

struct M4aTags {
    std::string title, artist, album, album_artist;   // UTF-8; an empty one is left out
    int track = 0, tracks = 0;                        // trkn, when track > 0
    std::vector<uint8_t> cover_jpeg;                  // covr, when not empty
    int64_t duration_ms = 0;                          // set in mvhd, tkhd, mdhd and mehd when > 0
};

// `in` with its moov's durations set and its moov/udta replaced by one holding `t` (moov's other
// boxes kept in order). False with err for anything that is not ftyp, ..., moov, ... in well-formed
// boxes, or a moov past 4 GiB.
bool tag_m4a(const std::vector<uint8_t> &in, const M4aTags &t, std::vector<uint8_t> &out, std::string &err);

}  // namespace bbm
