// A fake SABR server that answers the way googlevideo did in gate 0.2 (shared by the SABR and fallback tests).
#pragma once
#include "proto/pb.h"
#include "stream/sabr_source.h"
#include "stream/ump.h"
#include "stream/webm_fixture.h"

#include <chrono>
#include <string>
#include <thread>
#include <vector>

using namespace bbm;
using webm_fixture::Bytes;

struct Seen { int64_t player_ms = 0; bool initialized = false; int buf_first = 0, buf_last = 0; std::string cookie; };

struct FakeSabr {
    webm_fixture::File file = webm_fixture::make({0, 10000, 20000, 30000, 40000}, {1000, 1200, 900, 1100, 300}, 43500.0);
    std::vector<int64_t> starts{0, 10000, 20000, 30000, 40000}, durs{10000, 10000, 10000, 10000, 3500};
    std::vector<Seen> seen;
    std::vector<std::string> urls;
    bool init_with_first = true, send_nothing = false, short_segment = false, block = false;
    int fail_rn = 0;
    std::string fail;  // error, attest, reload, http403, redirect

    StreamInfo info() const {
        StreamInfo si;
        si.client = "IOS";
        si.client_id = 5;
        si.client_version = "21.26.4";
        si.itag = 251;
        si.last_modified = 1700000000000001;
        si.content_length = int64_t(file.whole().size());
        si.duration_ms = 43000;
        si.sabr_url = "https://example.invalid/sabr?x=1";
        si.ustreamer_config = "AAEC";
        return si;
    }

    void media(Bytes &out, uint32_t id, int itag, int seg, const Bytes &data) {
        PbWriter h;
        h.varint(1, id).varint(3, uint64_t(itag)).varint(4, 1700000000000001);
        if (seg == 0) {
            h.varint(8, 1);
        } else {
            PbWriter tr;
            tr.varint(1, uint64_t(starts[size_t(seg - 1)])).varint(2, uint64_t(durs[size_t(seg - 1)])).varint(3, 1000);
            h.varint(9, uint64_t(seg)).message(15, tr);
        }
        ump_write_part(out, ump::MEDIA_HEADER, h.data());
        size_t half = data.size() / 2;
        for (auto [a, b] : {std::pair{size_t(0), half}, std::pair{half, data.size()}}) {
            Bytes m{uint8_t(id)};
            m.insert(m.end(), data.begin() + long(a), data.begin() + long(b));
            ump_write_part(out, ump::MEDIA, m);
        }
        ump_write_part(out, ump::MEDIA_END, Bytes{uint8_t(id)});
    }

    HttpResponse serve(const HttpRequest &req) {
        urls.push_back(req.url);
        const int rn = std::stoi(req.url.substr(req.url.rfind("&rn=") + 4));
        HttpResponse resp;
        resp.status = 200;
        auto stream = [&](const Bytes &out, size_t chunk) {  // the body, a few bytes at a time
            for (size_t at = 0; at < out.size(); at += chunk)
                if (!req.on_data(out.data() + at, std::min(chunk, out.size() - at))) {
                    resp.error = "aborted by on_data";
                    return;
                }
        };
        if (block && rn > 1) {
            while (!req.cancel->load()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
            resp.error = "cancelled";
            return resp;
        }
        if (fail_rn == rn && fail == "http403") {
            resp.status = 403;
            std::string html = "<html>Forbidden</html>";
            stream(Bytes(html.begin(), html.end()), 5);
            return resp;
        }
        Bytes body(req.body.begin(), req.body.end());
        PbMsg msg(body), range(msg.bytes(3));
        Seen s;
        s.player_ms = int64_t(PbMsg(msg.bytes(1)).u(28));
        s.initialized = msg.has(2);
        s.buf_first = int(range.u(4));
        s.buf_last = int(range.u(5));
        s.cookie = std::string(PbMsg(msg.bytes(19)).str(3));
        seen.push_back(s);

        Bytes out;
        ump_write_part(out, ump::REQUEST_IDENTIFIER, Bytes{1, 2, 3});
        if (!send_nothing && !s.initialized) {
            PbWriter fid;
            fid.varint(1, 251).varint(2, 1700000000000001);
            ump_write_part(out, ump::FORMAT_INITIALIZATION_METADATA, PbWriter().message(2, fid).varint(4, 5).data());
            media(out, 0, 251, 0, file.head);
            if (init_with_first) media(out, 1, 251, 1, file.clusters[0]);
        } else if (!send_nothing) {
            media(out, 9, 140, 3, Bytes(50, 0xEE));  // another format: ignored
            int seg = s.buf_last ? s.buf_last + 1 : 1;
            if (!s.buf_last)
                while (seg < 5 && starts[size_t(seg)] <= s.player_ms) seg++;
            if (seg <= 5) {
                Bytes data = file.clusters[size_t(seg - 1)];
                if (short_segment) data.pop_back();
                media(out, 2, 251, seg, data);
            }
        }
        ump_write_part(out, ump::NEXT_REQUEST_POLICY,
                       PbWriter().varint(1, 15000).bytes(7, Bytes{'c', uint8_t('0' + rn)}).data());
        if (fail_rn == rn && fail == "error")
            ump_write_part(out, ump::SABR_ERROR, PbWriter().string(1, "sabr.test").varint(2, 7).data());
        else if (fail_rn == rn && fail == "attest")
            ump_write_part(out, ump::STREAM_PROTECTION_STATUS, PbWriter().varint(1, 3).data());
        else if (fail_rn == rn && fail == "reload")
            ump_write_part(out, ump::RELOAD_PLAYER_RESPONSE, PbWriter().message(1, PbWriter().string(1, "tok\"1")).data());
        else if (fail_rn == rn && fail == "redirect")
            ump_write_part(out, ump::SABR_REDIRECT, PbWriter().string(1, "https://other.invalid/sabr?y=2").data());
        else
            ump_write_part(out, ump::STREAM_PROTECTION_STATUS, PbWriter().varint(1, 1).data());
        stream(out, 7);
        return resp;
    }
    HttpSend sender() {
        return [this](const HttpRequest &r) { return serve(r); };
    }
};
