// FAAD2 behind a small class: AAC frames in, stereo floats (±1) at the stream's own rate out.
#pragma once
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "media/webm_demux.h"   // Packet

namespace bbm {

class AacDecoder {
public:
    AacDecoder() = default;
    ~AacDecoder();
    AacDecoder(const AacDecoder &) = delete;
    AacDecoder &operator=(const AacDecoder &) = delete;

    bool init(std::span<const uint8_t> config, std::string &err);   // an AudioSpecificConfig; starts afresh
    // One frame, its stereo samples in pcm (a mono one's twice). The first frame after init() gives none: its
    // samples need the frame before it.
    bool decode(const Packet &p, std::vector<float> &pcm, std::string &err);
    int rate() const { return rate_; }

private:
    void close();
    void *dec_ = nullptr;   // NeAACDecHandle
    int rate_ = 0;
};

}  // namespace bbm
