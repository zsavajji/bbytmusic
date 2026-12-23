// WebM (Opus) or MP4 (AAC) bytes in, interleaved 48 kHz PCM out, for one track at a time: the demuxer and
// the decoder with the skip and the position bookkeeping that a seek needs. Not thread-safe.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "media/aac_decoder.h"
#include "media/mp4_demux.h"
#include "media/opus_decoder.h"
#include "media/resampler.h"
#include "media/webm_demux.h"

namespace bbm {

class DecodeChain {
public:
    enum Result { Frames, NeedData, Error };

    void reset() { dm_.reset(); mp4_.reset(); }   // drop buffered bytes (after a seek or a failure)
    // Starts a track from its init bytes. first_segment 0 skips the file's pre_skip; any other
    // segment skips the decoder's pre-roll. Frames before target_ms are decoded and dropped.
    bool begin(const std::vector<uint8_t> &init, int first_segment, int64_t target_ms, std::string &err);
    bool feed(const std::vector<uint8_t> &bytes, std::string &err);
    // Decodes one packet; pcm is replaced (it can come back empty while frames are dropped).
    Result next(std::vector<int16_t> &pcm, std::string &err);
    int channels() const { return aac_ ? 2 : dm_.channels(); }
    int64_t position_ms() const { return cursor_ / 48; }   // track time of the next frame

private:
    bool next_aac(std::vector<int16_t> &pcm, Result &res, std::string &err);   // false: res is the answer

    bool aac_ = false;   // the track is MP4: mp4_, aac_dec_ and resampler_, not dm_ and dec_
    Mp4Demuxer mp4_;
    AacDecoder aac_dec_;
    Resampler resampler_;
    std::vector<float> aac_pcm_;
    WebmDemuxer dm_;
    OpusDecoder dec_;
    int64_t cursor_ = 0, target_ = 0;   // in frames at 48 kHz
    int skip_ = 0;
    bool first_ = true;
};

}  // namespace bbm
