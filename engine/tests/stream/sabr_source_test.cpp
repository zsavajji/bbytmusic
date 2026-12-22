// SabrSource against a fake SABR server that answers the way googlevideo did in gate 0.2:
// one segment per request, the init segment (and segment 1) to an uninitialized client.
#include "check.h"
#include "fake_sabr.h"
#include "proto/pb.h"
#include "stream/resolve.h"
#include "stream/sabr_source.h"
#include "stream/ump.h"
#include "stream/webm_fixture.h"

#include <chrono>
#include <string>
#include <thread>
#include <vector>

using namespace bbm;
using webm_fixture::Bytes;

static void sequential() {
    FakeSabr fake;
    SabrSource src(fake.info(), fake.sender());
    std::string err;
    CHECK(src.open(err));
    CHECK(src.init() == fake.file.head);
    CHECK_EQ(src.segment_count(), 5);
    CHECK_EQ(src.duration_ms(), 43500);
    CHECK_EQ(src.segment_at(25000), 2);
    Bytes whole = src.init();
    for (int i = 0; i < 5; i++) {
        Segment seg;
        CHECK(src.read(i, seg, err));
        CHECK(seg.bytes == fake.file.clusters[size_t(i)]);
        CHECK_EQ(seg.start_ms, fake.starts[size_t(i)]);
        CHECK_EQ(seg.duration_ms, fake.durs[size_t(i)]);
        whole.insert(whole.end(), seg.bytes.begin(), seg.bytes.end());
    }
    CHECK(whole == fake.file.whole());
    CHECK_EQ(src.requests(), 5);  // the first brought the init segment and segment 1
    CHECK_EQ(fake.seen.size(), size_t(5));
    if (fake.seen.size() != 5) return;
    CHECK(!fake.seen[0].initialized && fake.seen[0].player_ms == 0 && fake.seen[0].buf_last == 0);
    for (size_t r = 1; r < 5; r++) {  // each continues from the end of what is buffered
        CHECK(fake.seen[r].initialized);
        CHECK_EQ(fake.seen[r].buf_first, 1);
        CHECK_EQ(fake.seen[r].buf_last, int(r));
        CHECK_EQ(fake.seen[r].player_ms, fake.starts[r]);
        CHECK_EQ(fake.seen[r].cookie, "c" + std::to_string(r));  // the last policy's cookie, back
        CHECK(fake.urls[r] == "https://example.invalid/sabr?x=1&rn=" + std::to_string(r + 1));
    }
    Segment seg;
    CHECK(!src.read(5, seg, err));
    CHECK(!src.read(-1, seg, err));
}

static void seeks() {
    FakeSabr fake;
    SabrSource src(fake.info(), fake.sender());
    std::string err;
    Segment seg;
    CHECK(src.open(err));
    CHECK(src.read(3, seg, err));  // a seek: player time at its start, nothing buffered
    CHECK(seg.bytes == fake.file.clusters[3]);
    CHECK(fake.seen.size() == 2 && fake.seen[1].player_ms == 30000 && fake.seen[1].buf_last == 0);
    CHECK(src.read(4, seg, err));  // goes on from there
    CHECK(seg.bytes == fake.file.clusters[4]);
    CHECK(fake.seen.size() == 3 && fake.seen[2].buf_first == 4 && fake.seen[2].buf_last == 4 &&
          fake.seen[2].player_ms == 40000);
    CHECK(src.read(1, seg, err));  // back: a seek again
    CHECK(seg.bytes == fake.file.clusters[1]);
    CHECK(fake.seen.size() == 4 && fake.seen[3].player_ms == 10000 && fake.seen[3].buf_last == 0);
    CHECK(src.read(1, seg, err));  // the same one twice: asked for again
    CHECK(seg.bytes == fake.file.clusters[1]);
    CHECK_EQ(fake.seen.size(), size_t(5));

    FakeSabr bare;  // the init segment alone at first; segment 0 is then asked for at 0 ms
    bare.init_with_first = false;
    SabrSource src2(bare.info(), bare.sender());
    CHECK(src2.open(err));
    CHECK(src2.read(0, seg, err));
    CHECK(seg.bytes == bare.file.clusters[0]);
    CHECK(bare.seen.size() == 2 && bare.seen[1].initialized && bare.seen[1].player_ms == 0);
}

static std::string fail_at(const std::string &kind, int rn, bool &ok) {
    FakeSabr fake;
    fake.fail = kind;
    fake.fail_rn = rn;
    SabrSource src(fake.info(), fake.sender());
    std::string err;
    Segment seg;
    ok = src.open(err) && src.read(0, seg, err) && src.read(1, seg, err) && src.read(2, seg, err);
    return err;
}

static void errors() {
    bool ok;
    CHECK_EQ(fail_at("error", 2, ok), "sabr: SABR_ERROR sabr.test (code 7)");
    CHECK(!ok);
    CHECK(fail_at("attest", 1, ok).find("attestation required") != std::string::npos);
    CHECK(!ok);
    set_reload_token("", "");
    CHECK(fail_at("reload", 3, ok).find("reload") != std::string::npos);
    CHECK(!ok);
    CHECK(has_reload_token(FakeSabr().info().video_id));   // kept for the next /player of that video
    CHECK(!has_reload_token("another"));
    set_reload_token("", "");
    CHECK_EQ(fail_at("http403", 2, ok), "sabr: http 403");
    CHECK(!ok);
    fail_at("redirect", 2, ok);
    CHECK(ok);
    {
        FakeSabr fake;
        fake.fail = "redirect";
        fake.fail_rn = 2;
        SabrSource src(fake.info(), fake.sender());
        std::string err;
        Segment seg;
        CHECK(src.open(err) && src.read(1, seg, err) && src.read(2, seg, err));
        CHECK(fake.urls.size() == 3 && fake.urls[2] == "https://other.invalid/sabr?y=2&rn=3");
    }
    std::string err;
    Segment seg;
    {
        FakeSabr fake;  // a segment one byte short of what the cues say
        SabrSource src(fake.info(), fake.sender());
        CHECK(src.open(err));
        fake.short_segment = true;
        CHECK(!src.read(1, seg, err));
        CHECK(err.find("the cues say") != std::string::npos);
    }
    {
        FakeSabr fake;  // answers without media: gives up after a few
        SabrSource src(fake.info(), fake.sender());
        CHECK(src.open(err));
        fake.send_nothing = true;
        CHECK(!src.read(2, seg, err));
        CHECK(err.find("not received") != std::string::npos);
        CHECK(fake.seen.size() < 10);
    }
    {
        FakeSabr fake;
        fake.send_nothing = true;
        SabrSource src(fake.info(), fake.sender());
        CHECK(!src.open(err));
        CHECK(err.find("no init segment") != std::string::npos);
    }
    {
        FakeSabr fake;
        StreamInfo si = fake.info();
        si.sabr_url.clear();
        SabrSource src(si, fake.sender());
        CHECK(!src.open(err));
        CHECK(fake.urls.empty());
    }
}

static void cancel() {
    FakeSabr fake;
    SabrSource src(fake.info(), fake.sender());
    std::string err;
    Segment seg;
    CHECK(src.open(err));
    fake.block = true;  // the next request hangs until cancelled
    std::thread t([&] {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        src.cancel();
    });
    CHECK(!src.read(1, seg, err));
    t.join();
    CHECK(err.find("cancelled") != std::string::npos);
    fake.block = false;
    CHECK(src.read(1, seg, err));  // a read after the cancel runs normally
    CHECK(seg.bytes == fake.file.clusters[1]);
}

int main() {
    sequential();
    seeks();
    errors();
    cancel();
    return check_done();
}
