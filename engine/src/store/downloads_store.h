#pragma once
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "store/db.h"
#include "store/track_store.h"

namespace bbm {

// An album or a playlist whose tracks are downloaded; its tracks are in download_tracks, in order.
struct DownloadRow {
    std::string id, kind, title, subtitle, thumb;
    int64_t added_at = 0;     // unix seconds
    int total = 0, offline = 0;   // its tracks, and how many of them are whole in the song cache
    bool paused = false;          // its tracks are kept but no more are fetched
};

// One transaction: the tracks' rows are upserted, the download's row is written (a download already
// there keeps its added_at and its paused) and its tracks are replaced by `tracks`, in order; the ones in
// `offline_ids` are marked offline.
bool put_download(Db &db, const DownloadRow &d, const std::vector<TrackRow> &tracks, const std::set<std::string> &offline_ids,
                  std::string &err);
// True when it was not there too. The tracks' rows stay.
bool remove_download(Db &db, const std::string &id, std::string &err);
// Newest first (ties by rowid, newest first), with `total` and `offline` counted.
bool list_downloads(Db &db, std::vector<DownloadRow> &out, std::string &err);
// One download's tracks in order, each with whether it is offline; a track whose row is missing is left out.
bool list_download_tracks(Db &db, const std::string &id, std::vector<std::pair<TrackRow, bool>> &out, std::string &err);
// Every (download id, track id) of every download in order, and the ids of the tracks marked offline.
bool all_download_tracks(Db &db, std::vector<std::pair<std::string, std::string>> &out, std::set<std::string> &offline_ids,
                         std::string &err);
// An id that is not there is left as it is, and succeeds.
bool set_download_paused(Db &db, const std::string &id, bool paused, std::string &err);
// The ids of the downloads that are paused.
bool paused_downloads(Db &db, std::set<std::string> &out, std::string &err);
// Marks the track offline in every download that holds it.
bool set_track_offline(Db &db, const std::string &track_id, std::string &err);

}  // namespace bbm
