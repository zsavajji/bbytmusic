#include "media/resampler.h"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace bbm {
namespace {

int16_t to_s16(float v) { return int16_t(std::clamp(std::lrintf(v * 32768.0f), -32768L, 32767L)); }

double bessel0(double x) {
    double sum = 1, term = 1;
    for (int k = 1; k < 30; k++) sum += term *= (x / (2 * k)) * (x / (2 * k));
    return sum;
}

}  // namespace

bool Resampler::init(int rate, std::string &err) {
    if (rate < 8000 || rate > 48000 || 48000 / std::gcd(rate, 48000) > 640) {
        err = "audio at " + std::to_string(rate) + " Hz is not supported";
        return false;
    }
    phase_ = 0;
    buf_.assign(size_t(kTaps / 2 - 1) * 2, 0.0f);   // the history before the first frame
    if (rate == rate_) return true;
    rate_ = rate;
    const int g = std::gcd(rate, 48000);
    up_ = 48000 / g;
    down_ = rate / g;
    // Kaiser, beta 8 (80 dB), cut at 0.96 of the input's Nyquist: flat to 18.8 kHz for 44.1 kHz.
    constexpr double kPi = 3.14159265358979323846, kBeta = 8, kCut = 0.96;
    table_.resize(size_t(up_) * kTaps);
    for (int p = 0; p < up_; p++) {
        float *row = &table_[size_t(p) * kTaps];
        double sum = 0;
        for (int k = 0; k < kTaps; k++) {
            const double x = k - (kTaps / 2 - 1) - double(p) / up_, w = x / (kTaps / 2);
            const double sinc = x == 0 ? kCut : std::sin(kPi * kCut * x) / (kPi * x);
            const double h = std::fabs(w) >= 1 ? 0 : sinc * bessel0(kBeta * std::sqrt(1 - w * w)) / bessel0(kBeta);
            row[k] = float(h);
            sum += h;
        }
        for (int k = 0; k < kTaps; k++) row[k] = float(row[k] / sum);
    }
    return true;
}

void Resampler::process(const float *in, size_t frames, std::vector<int16_t> &out) {
    if (up_ == down_) {
        for (size_t i = 0; i < frames * 2; i++) out.push_back(to_s16(in[i]));
        return;
    }
    buf_.insert(buf_.end(), in, in + frames * 2);
    size_t at = 0;
    for (; at + kTaps <= buf_.size() / 2;) {
        const float *x = &buf_[at * 2], *h = &table_[size_t(phase_) * kTaps];
        float l = 0, r = 0;
        for (int k = 0; k < kTaps; k++) {
            l += x[2 * k] * h[k];
            r += x[2 * k + 1] * h[k];
        }
        out.push_back(to_s16(l));
        out.push_back(to_s16(r));
        phase_ += down_;
        at += size_t(phase_ / up_);
        phase_ %= up_;
    }
    buf_.erase(buf_.begin(), buf_.begin() + std::ptrdiff_t(at * 2));
}

}  // namespace bbm
