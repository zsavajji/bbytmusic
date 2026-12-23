// Stereo floats at the stream's rate in, 16-bit stereo at 48 kHz out: a polyphase windowed sinc.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace bbm {

class Resampler {
public:
    bool init(int rate, std::string &err);   // 8 to 48 kHz; starts afresh
    // Appends to out. The output is aligned with the input: its frame 0 is the input's frame 0.
    // ponytail: the last kTaps / 2 input frames stay inside (0.5 ms at a track's end), no flush.
    void process(const float *in, size_t frames, std::vector<int16_t> &out);

private:
    static constexpr int kTaps = 48;
    int rate_ = 0, up_ = 1, down_ = 1;   // 160 / 147 for 44.1 kHz
    std::vector<float> table_;           // up_ rows of kTaps
    std::vector<float> buf_;             // interleaved, not yet consumed
    int phase_ = 0;                      // in 1/up_ of an input frame
};

}  // namespace bbm
