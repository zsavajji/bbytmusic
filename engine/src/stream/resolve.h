// From a video id to a StreamInfo, through /youtubei/v1/player, anonymous, no PO token.
#pragma once
#include <string>
#include <string_view>

#include "stream/clients.h"
#include "stream/source.h"

namespace bbm {

// What a caller wants of /player: the audio to play (Opus first, DASH or SABR), or AAC to keep
// (itag 140 with a direct url, nothing else: the file is saved whole).
enum class Want { Play, Aac };

// The visitor data sent with /player. Unless set here first (the InnerTube module shares its
// own), resolve() fetches it once, from a WEB_REMIX search's responseContext.visitorData.
void set_visitor_data(std::string visitor);

// YouTube refused (403) a url resolved with this visitor data: the next resolve() fetches another. Some ids
// get urls that stop at 1 MB, on every song (2026-12-23). Nothing happens if it is no longer the one in use.
void drop_visitor_data(const std::string &visitor);

// SABR asked for the /player answer again (RELOAD_PLAYER_RESPONSE): its token, which the next resolve() of
// that video sends back once. Without it YouTube goes on asking (SmartTube's ReloadPlaybackGate).
void set_reload_token(const std::string &video_id, std::string token);
bool has_reload_token(const std::string &video_id);

// Tries the clients of player_clients() in order: the first that gives a direct url wins;
// otherwise the first that gives SABR (never for Aac). err lists what each client said. When the
// network itself fails (no DNS, no connection: no client got an answer), it waits and tries again,
// up to ~15 s.
bool resolve(const std::string &video_id, StreamInfo &out, std::string &err, Want want = Want::Play);

// One client's answer: true if it gives a direct url or SABR for the format. *net_error is set
// when the request got no answer at all (the transfer failed).
bool resolve_client(const std::string &video_id, const PlayerClient &client, StreamInfo &out, std::string &err,
                    bool *net_error = nullptr, Want want = Want::Play);

// The /player request's body. visitor and reload_token may be "".
std::string player_body(const PlayerClient &client, const std::string &video_id, const std::string &visitor,
                        const std::string &reload_token);

// One /player response: the audio format to play (Opus 251, else 250, else 249; AAC 140 only
// if there is no Opus) and everything StreamInfo holds. False if it is not playable, or has
// neither a direct url nor SABR for that format. For Aac: itag 140 with a direct url, or false.
bool parse_player_response(std::string_view json, const PlayerClient &client, StreamInfo &out, std::string &err,
                           Want want = Want::Play);

}  // namespace bbm
