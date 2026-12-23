// Mp4Demuxer: the input as the head and then as the fragments, in two chunks; every byte of every frame is read.
#include "fuzz.h"
#include "media/mp4_demux.h"

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    bbm::Mp4Demuxer d;
    std::string err;
    const std::span<const uint8_t> in(data, size);
    if (!d.begin(in, err)) return 0;
    volatile uint8_t sum = 0;
    for (const auto &part : {in.first(size / 2), in.subspan(size / 2)}) {
        if (!d.feed(part, err)) return 0;
        bbm::Packet p;
        int64_t pts;
        while (d.next(p, pts))
            for (size_t i = 0; i < p.size; i++) sum = uint8_t(sum + p.data[i]);
    }
    return 0;
}
