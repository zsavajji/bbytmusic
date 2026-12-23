// Demuxer for YouTube's fragmented MP4 audio (itag 140): the head, then moof + mdat pairs in, AAC frames out.
#pragma once
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "media/webm_demux.h"   // Packet

namespace bbm {

class Mp4Demuxer {
public:
    bool begin(std::span<const uint8_t> head, std::string &err);   // the moov: what the track is; drops buffered bytes
    bool feed(std::span<const uint8_t> bytes, std::string &err);   // any chunking
    // The next frame; its data is valid until the next feed(). pts: in ticks of timescale(), the lead-in (the
    // edit list's media time) taken off, so the lead-in's frames are before 0. False: more bytes, or error().
    bool next(Packet &out, int64_t &pts);
    void reset();

    int timescale() const { return scale_; }
    const std::vector<uint8_t> &config() const { return config_; }   // the AudioSpecificConfig
    const std::string &error() const { return error_; }

private:
    struct Frame { size_t at, size; int64_t pts; };   // at: in buf_
    bool parse_moof(std::span<const uint8_t> body, size_t start, size_t data, size_t end);

    std::vector<uint8_t> buf_;
    size_t pos_ = 0;               // where the next moof is looked for
    std::vector<Frame> frames_;    // of the pair last parsed
    size_t next_ = 0;
    int scale_ = 0;
    int64_t lead_in_ = 0;
    uint32_t def_duration_ = 0, def_size_ = 0;   // trex
    std::vector<uint8_t> config_;
    std::string error_;
};

}  // namespace bbm
