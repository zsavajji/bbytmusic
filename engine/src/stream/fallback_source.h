// A direct url first; once it answers 403 (YouTube refusing the client's format urls) the same
// /player answer's SABR url instead, as SmartTube does (VideoInfoServiceBase.getDashInfoRefused).
#pragma once
#include <atomic>

#include "stream/dash_source.h"
#include "stream/sabr_source.h"

namespace bbm {

class FallbackSource : public Source {
public:
    explicit FallbackSource(const StreamInfo &info, HttpSend dash_send = http_sender(),
                            HttpSend sabr_send = http_sender());
    bool open(std::string &err) override;
    const std::vector<uint8_t> &init() const override { return on_sabr_ ? sabr_.init() : dash_.init(); }
    int segment_count() const override { return on_sabr_ ? sabr_.segment_count() : dash_.segment_count(); }
    int64_t duration_ms() const override { return on_sabr_ ? sabr_.duration_ms() : dash_.duration_ms(); }
    int segment_at(int64_t ms) const override { return on_sabr_ ? sabr_.segment_at(ms) : dash_.segment_at(ms); }
    bool read(int index, Segment &out, std::string &err) override;
    void cancel() override;   // both
    bool on_sabr() const { return on_sabr_; }

private:
    bool to_sabr(std::string &err);   // after a refused GET; false if SABR does not open either
    DashSource dash_;
    SabrSource sabr_;
    std::atomic<bool> on_sabr_{false};
};

// A url was refused and SABR played instead within the last hour: make_source() then starts on SABR.
bool urls_refused();

}  // namespace bbm
