#include "player/decode_chain.h"

#include <algorithm>

#include "util/mp4_box.h"

namespace bbm {

bool DecodeChain::begin(const std::vector<uint8_t> &init, int first_segment, int64_t target_ms,
                        std::string &err) {
    reset();
    target_ = std::max<int64_t>(target_ms, 0) * 48;
    cursor_ = 0;
    first_ = true;
    aac_ = is_mp4(init);
    if (aac_) return mp4_.begin(init, err) && aac_dec_.init(mp4_.config(), err) && resampler_.init(aac_dec_.rate(), err);
    if (!dm_.feed(init, err)) return false;
    if (!dm_.has_header()) { err = "webm: no Opus header in the init bytes"; return false; }
    if (!dec_.init(dm_.channels(), err)) return false;
    int64_t preroll = dm_.seek_preroll_ns() * 48 / 1000000;
    if (preroll <= 0) preroll = 3840;   // 80 ms
    skip_ = first_segment == 0 ? dm_.pre_skip() : int(preroll);
    dec_.set_skip(skip_);
    return true;
}

bool DecodeChain::feed(const std::vector<uint8_t> &bytes, std::string &err) {
    return aac_ ? mp4_.feed(bytes, err) : dm_.feed(bytes, err);
}

bool DecodeChain::next_aac(std::vector<int16_t> &pcm, Result &res, std::string &err) {
    Packet p;
    int64_t pts = 0;
    if (!mp4_.next(p, pts)) {
        err = mp4_.error();
        res = err.empty() ? NeedData : Error;
        return false;
    }
    if (!aac_dec_.decode(p, aac_pcm_, err)) {
        res = Error;
        return false;
    }
    if (aac_pcm_.empty()) return true;   // the first frame after a start or a seek
    if (first_) {   // before 0 in the lead-in, which target_ then drops
        cursor_ = pts * 48000 / mp4_.timescale();
        first_ = false;
    }
    resampler_.process(aac_pcm_.data(), aac_pcm_.size() / 2, pcm);
    return true;
}

DecodeChain::Result DecodeChain::next(std::vector<int16_t> &pcm, std::string &err) {
    pcm.clear();
    if (aac_) {
        Result res;
        if (!next_aac(pcm, res, err)) return res;
    } else {
        Packet p;
        if (!dm_.next(p)) {
            if (!dm_.error().empty()) { err = dm_.error(); return Error; }
            return NeedData;
        }
        // A packet at pts p holds frames p*48 - pre_skip + i; the decoder drops the first skip_.
        if (first_) {
            cursor_ = p.pts_ms * 48 - dm_.pre_skip() + skip_;
            first_ = false;
        }
        if (!dec_.decode(p, pcm, err)) return Error;
    }
    const int ch = channels();
    const int64_t n = int64_t(pcm.size()) / ch;
    if (cursor_ < target_) {
        const int64_t drop = std::min(n, target_ - cursor_);
        pcm.erase(pcm.begin(), pcm.begin() + drop * ch);
    }
    cursor_ += n;
    return Frames;
}

}  // namespace bbm
