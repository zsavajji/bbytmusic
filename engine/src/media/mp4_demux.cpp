#include "media/mp4_demux.h"

#include "util/mp4_box.h"

namespace bbm {
namespace {

using Bytes = std::span<const uint8_t>;
constexpr size_t kMaxBuffer = size_t(16) << 20;   // a pair is about 160 KB
constexpr size_t kMaxFrames = 100000;             // per pair; about 430

// The body of the MPEG-4 descriptor `tag` at the reader; empty if it is another one or does not fit.
Bytes descriptor(BeReader &r, uint8_t tag) {
    if (r.u(1) != tag) return {};
    size_t n = 0;
    for (int i = 0; i < 4; i++) {
        const uint64_t b = r.u(1);
        n = n << 7 | (b & 0x7f);
        if (!(b & 0x80)) break;
    }
    const Bytes rest = r.rest();
    return n <= rest.size() ? rest.first(n) : Bytes();
}

// esds: ES_Descriptor > DecoderConfigDescriptor > DecoderSpecificInfo, the AudioSpecificConfig.
Bytes audio_config(Bytes esds) {
    BeReader r(esds);
    r.skip(4);
    BeReader es(descriptor(r, 3));
    es.skip(2);
    const uint64_t flags = es.u(1);
    if (flags & 0x80) es.skip(2);
    if (flags & 0x40) es.skip(size_t(es.u(1)));
    if (flags & 0x20) es.skip(2);
    BeReader dec(descriptor(es, 4));
    dec.skip(13);
    return descriptor(dec, 5);
}

}  // namespace

bool Mp4Demuxer::begin(Bytes head, std::string &err) {
    reset();
    scale_ = 0;
    lead_in_ = 0;
    def_duration_ = def_size_ = 0;
    config_.clear();
    const Bytes moov = mp4_child(head, mp4_type("moov"));
    const Bytes trak = mp4_child(moov, mp4_type("trak")), mdia = mp4_child(trak, mp4_type("mdia"));
    const Bytes stbl = mp4_child(mp4_child(mdia, mp4_type("minf")), mp4_type("stbl"));
    BeReader stsd(mp4_child(stbl, mp4_type("stsd")));
    stsd.skip(8);   // version, flags, the count
    BeReader entry(mp4_child(stsd.rest(), mp4_type("mp4a")));
    entry.skip(28);   // an audio sample entry's own fields
    const Bytes config = audio_config(mp4_child(entry.rest(), mp4_type("esds")));
    if (config.empty()) {
        err = "mp4: no AAC track in the head";
        return false;
    }
    config_.assign(config.begin(), config.end());

    BeReader mdhd(mp4_child(mdia, mp4_type("mdhd")));
    const bool v1 = mdhd.u(1) == 1;
    mdhd.skip(3 + (v1 ? 16 : 8));
    const uint64_t scale = mdhd.u(4);
    if (scale == 0 || scale > 192000) {
        err = "mp4: bad timescale";
        return false;
    }
    scale_ = int(scale);

    BeReader elst(mp4_child(mp4_child(trak, mp4_type("edts")), mp4_type("elst")));
    const bool e1 = elst.u(1) == 1;
    elst.skip(3 + 4 + (e1 ? 8 : 4));   // flags, the count, the first edit's duration
    const uint64_t media_time = elst.u(e1 ? 8 : 4);
    if (elst.ok && media_time <= scale) lead_in_ = int64_t(media_time);   // over a second is no lead-in

    BeReader trex(mp4_child(mp4_child(moov, mp4_type("mvex")), mp4_type("trex")));
    trex.skip(12);   // version, flags, the track, the sample description
    def_duration_ = uint32_t(trex.u(4));
    def_size_ = uint32_t(trex.u(4));
    return true;
}

void Mp4Demuxer::reset() {
    buf_.clear();
    frames_.clear();
    pos_ = next_ = 0;
    error_.clear();
}

bool Mp4Demuxer::feed(Bytes bytes, std::string &err) {
    if (error_.empty() && next_ == frames_.size() && pos_ > 0) {   // every frame is out: drop what they were in
        buf_.erase(buf_.begin(), buf_.begin() + std::ptrdiff_t(pos_));
        frames_.clear();
        pos_ = next_ = 0;
    }
    if (error_.empty() && bytes.size() > kMaxBuffer - buf_.size()) error_ = "mp4: too much buffered";
    if (!error_.empty()) {
        err = error_;
        return false;
    }
    buf_.insert(buf_.end(), bytes.begin(), bytes.end());
    return true;
}

// One traf's frames. Offsets count from the moof's start; the bytes must lie in the mdat, [data, end).
bool Mp4Demuxer::parse_moof(Bytes body, size_t start, size_t data, size_t end) {
    const Bytes traf = mp4_child(body, mp4_type("traf"));
    BeReader tfhd(mp4_child(traf, mp4_type("tfhd")));
    const uint64_t tf = tfhd.u(4) & 0xffffff;
    tfhd.skip(4);
    if (tf & 0x1) return false;   // an offset in the file, which is not known here
    if (tf & 0x2) tfhd.skip(4);
    const uint64_t duration = tf & 0x8 ? tfhd.u(4) : def_duration_;
    const uint64_t size = tf & 0x10 ? tfhd.u(4) : def_size_;
    BeReader tfdt(mp4_child(traf, mp4_type("tfdt")));
    const bool v1 = tfdt.u(1) == 1;
    tfdt.skip(3);
    const uint64_t base = tfdt.u(v1 ? 8 : 4);
    if (!tfhd.ok || !tfdt.ok || base > uint64_t(INT64_MAX) / 2) return false;

    int64_t pts = int64_t(base) - lead_in_;
    size_t at = data;
    Mp4Box b;
    for (size_t pos = 0; mp4_next(traf, pos, b);) {
        if (b.type != mp4_type("trun")) continue;
        BeReader r(b.body);
        const uint64_t f = r.u(4) & 0xffffff, count = r.u(4);
        if (f & 0x1) {
            const uint64_t offset = r.u(4);
            if (offset > end - start) return false;
            at = start + size_t(offset);
        }
        if (f & 0x4) r.skip(4);
        for (uint64_t i = 0; i < count; i++) {
            const uint64_t d = f & 0x100 ? r.u(4) : duration, n = f & 0x200 ? r.u(4) : size;
            if (f & 0x400) r.skip(4);
            if (f & 0x800) r.skip(4);
            if (!r.ok || n == 0 || at < data || n > end - at || frames_.size() >= kMaxFrames) return false;
            frames_.push_back({at, size_t(n), pts});
            at += size_t(n);
            pts += int64_t(d);
        }
    }
    return true;
}

bool Mp4Demuxer::next(Packet &out, int64_t &pts) {
    while (error_.empty()) {
        if (next_ < frames_.size()) {
            const Frame &f = frames_[next_++];
            out.pts_ms = f.pts * 1000 / scale_;
            out.data = &buf_[f.at];
            out.size = f.size;
            pts = f.pts;
            return true;
        }
        const Bytes d(buf_);
        BeReader r(d.subspan(pos_));
        const uint64_t size = r.u(4), type = r.u(4);
        if (!r.ok) return false;
        if (size < 8 || size > kMaxBuffer) {
            error_ = "mp4: bad box size";
            return false;
        }
        size_t p = pos_;
        Mp4Box moof, mdat;
        if (!mp4_next(d, p, moof)) return false;   // not whole yet
        if (type != mp4_type("moof")) {            // styp, sidx, an mdat without its moof
            pos_ = p;
            continue;
        }
        const size_t data = p + 8;
        if (!mp4_next(d, p, mdat)) {   // not there yet, unless its size can never be
            BeReader m(d.subspan(data - 8));
            const uint64_t n = m.u(4);
            if (m.ok && (n < 8 || n > kMaxBuffer)) error_ = "mp4: bad box size";
            return false;
        }
        frames_.clear();
        next_ = 0;
        if (scale_ == 0 || mdat.type != mp4_type("mdat") || !parse_moof(moof.body, pos_, data, p)) {
            frames_.clear();
            error_ = "mp4: malformed fragment";
            return false;
        }
        pos_ = p;
    }
    return false;
}

}  // namespace bbm
