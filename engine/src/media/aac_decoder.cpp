#include "media/aac_decoder.h"

#include <neaacdec.h>

namespace bbm {

AacDecoder::~AacDecoder() { close(); }

void AacDecoder::close() {
    if (dec_) NeAACDecClose(dec_);
    dec_ = nullptr;
}

bool AacDecoder::init(std::span<const uint8_t> config, std::string &err) {
    close();
    dec_ = NeAACDecOpen();
    if (!dec_) { err = "aac: no decoder"; return false; }
    NeAACDecConfigurationPtr c = NeAACDecGetCurrentConfiguration(dec_);
    c->outputFormat = FAAD_FMT_FLOAT;
    c->downMatrix = 1;                 // more than two channels: stereo
    c->dontUpSampleImplicitSBR = 1;
    NeAACDecSetConfiguration(dec_, c);
    std::vector<uint8_t> bytes(config.begin(), config.end());   // its API takes no const
    unsigned long rate = 0;
    unsigned char channels = 0;
    if (NeAACDecInit2(dec_, bytes.data(), static_cast<unsigned long>(bytes.size()), &rate, &channels) != 0) {
        close();
        err = "aac: a configuration FAAD2 does not take";
        return false;
    }
    rate_ = int(rate);
    return true;
}

bool AacDecoder::decode(const Packet &p, std::vector<float> &pcm, std::string &err) {
    pcm.clear();
    if (!dec_ || !p.data || p.size == 0) { err = "aac: nothing to decode"; return false; }
    NeAACDecFrameInfo info;
    const auto *s = static_cast<const float *>(
        NeAACDecDecode(dec_, &info, const_cast<unsigned char *>(p.data), static_cast<unsigned long>(p.size)));
    if (info.error) {
        err = std::string("aac: ") + NeAACDecGetErrorMessage(info.error);
        return false;
    }
    if (!s || info.samples == 0) return true;
    if (info.channels == 2) {
        pcm.assign(s, s + info.samples);
    } else if (info.channels == 1) {
        for (unsigned long i = 0; i < info.samples; i++) pcm.insert(pcm.end(), 2, s[i]);
    } else {
        err = "aac: " + std::to_string(int(info.channels)) + " channels";
        return false;
    }
    return true;
}

}  // namespace bbm
