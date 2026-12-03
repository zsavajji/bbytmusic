# BBMusic plan: downloads

Written 2026-12-03. It takes item 6.2 of `PLAN.md` ("Downloads: pin a track, an album, a playlist;
offline mode; the storage page") out of "not for now", and adds the export of §4.5.

## What the user decided (2026-12-03)

- Asked "can we implement downloads here?", then, between in-app downloads of albums and
  playlists, an export to `shared/music`, or both: "i would like both".

- Later that day, on single songs: "download and favorites should be different features, so if
  i set a song as favourite i can see it in favorites and stream it, or download it to have it on
  demand. one song i have downloaded offline should also be reported as offline with an icon on
  its row and in now playing so it is identified quickly". The Download action goes in every
  song row's menu and in Now Playing's ("Row menus + Now Playing"). So favourites stop being
  downloaded (that was my reading of "to be used offline" on 2026-11-20, `phase4.md`), a song can
  be a download of its own, and a downloaded song shows "↓" before its duration on every row
  (U+2193 is in Slate Pro, the system font, checked on the Q10's font file) and an icon in Now
  Playing.

## What exists

Until 2026-12-03 favourites were single-track downloads (`docs/plan/phase4.md`, "Favourites");
they are a plain list since, and the downloader below serves the downloads only. Adding one
queued its audio on the engine's downloader thread (`engine/src/engine/favorites.cpp`), the song
cache never evicts it (`SegmentCache::set_kept`), Clear cache keeps it, and a whole track plays
with no network. The cache holds Opus in WebM (itags 251/250/249), one folder per track.

## Part 1: albums and playlists in the app

My defaults, to be confirmed:

1. **A download is an album, a playlist, or one song** (video, episode). Download/Remove
   Download goes in the album and playlist pages' action bar; a song's Download in every song
   row's menu and in Now Playing's (2026-12-03, see above). Favourites are not downloads.
2. **The engine reads the list itself** (`browse` of the `MPRE…`/`VL…` id, then every
   `browse_more` page; capped at 500 tracks), not what the UI has scrolled through.
3. **Store**: schema step 3, `downloads(id, title, subtitle, thumb, kind, added_at)` and
   `download_tracks(download_id, position, track_id)`; the tracks' rows go in `tracks`, as
   favourites do. A track is kept when it is a favourite or in any download.
4. **One downloader** for favourites and downloads: today's thread and queue, one track at a time,
   any network (no Wi-Fi-only switch for now). A track that fails is retried at the next start, as
   favourites are.
5. **Cache cap**: downloads count toward it, like favourites. What does not fit stays "not
   downloaded yet"; the Downloads page says so and points to Settings → cache size. No storage
   page beyond that line (the total in use, and what downloads hold).
6. **Removing** a download unkeeps its tracks (unless a favourite or another download holds them):
   they stay in the cache as ordinary tracks, evicted when room is needed.
7. **Playlists are not synced**: what was read when downloading stays; "Refresh" in the
   download's menu reads the list again (new tracks queued, gone ones unkept).
8. **Offline**: Library gets a Downloads entry next to Favorites, reachable without network as
   Favorites is. Its page lists the downloads (cover, title, "12 of 14 offline"); a download opens
   a track list read from the store (FavoritesPage's code, taking a download id), so a downloaded
   album plays with no network. Play all / Shuffle there put the whole list in the queue.
9. **Protocol**: `downloads` (the list with counts), `download` (`{id, on}` to add/remove,
   `{id}` to ask; `on:true` on an existing one re-reads it, which is Refresh), `download_tracks`
   (`{id}`: the stored list with each track's `offline`), and a `download` event
   (`{id, on, total, offline}`) after each change and as tracks complete. In `docs/protocol.md`.
   The Library's account playlists (Liked Music included) are read through the TV client, as the
   `browse` command does.

## Part 2: export to `shared/music`

So the files are seen by the stock Music app and the file manager, and survive uninstalling.

**Gate first, on a phone** (no phone on the cable on 2026-12-03): which files does the stock Music
app play and show with their tags? Three 20 s test files in the session's scratchpad: an Ogg
Opus `.opus`, a plain `.m4a` (AAC) and a fragmented `.m4a` like YouTube's DASH itag 140. They are
pushed to `shared/music/BBMusic test/`; the user opens the Music app and says which play.

**Gate result (2026-12-03, the user):** "m4a plays, opus does not." So the export is `.m4a`
(the second case below). With the three files pushed to the Q10's `shared/music/BBMusic test/`:
"1 and 2 play, 2 shows no duration": the plain and the fragmented `.m4a` both play; the
fragmented one (ffmpeg's `empty_moov`, so `mvhd`/`tkhd`/`mdhd` durations are 0) shows none.
So the fragmented file is kept as it comes, with the duration written into those three fields
(and `mehd` if there is one), fixed-size, no offsets move. Whether the tags show and seeking
works in the fragmented file was not reported; check on the first real export.

What follows from the gate:

- **`.opus` plays**: export straight from the cache with no network: the WebM's Opus frames
  rewritten into Ogg pages (OpusHead from the track's CodecPrivate, OpusTags with title, artist,
  album, track number; the cover as `METADATA_BLOCK_PICTURE`). About 300 lines, unit-tested
  against `opusinfo`/`ffprobe` on the Mac.
- **Only `.m4a` plays**: the export downloads YouTube's AAC (itag 140, about 128 kbps) separately
  (the cache's Opus is not used; one more download per track), and writes the iTunes tags
  (`moov/udta/meta/ilst`, cover included). YTMusicWP's `M4aMetadataWriter` is the reference.
  Adding `udta` grows `moov`; in a fragmented file the `moof`s use `default-base-is-moof` or
  `sidx`-relative offsets, so nothing after it moves (to verify on itag 140's real bytes).
- **Neither**: no export; say so.

YouTube's itag 140 as the VISIONOS client gives it (measured 2026-12-03): a direct url with
ranges; `ftyp`, `moov` (`mvhd`, `tkhd`, `mdhd` durations all wrong: 1.5 s, 7 h, 9 h for a
7 min song; a `udta` with only `©too` "Google"), `sidx`, then `moof`/`mdat` pairs whose `tfhd`
has default-base-is-moof: every offset after `moov` is relative, so a bigger `moov` (tags, cover)
needs no patching elsewhere. The wrong durations are the likely reason the fragmented test file
showed none; the writer sets all three.

Built on the user's "ok go for the save" (2026-12-03) with these defaults; where they changed
from the list below: the action is "Save to Music" in a download's row menu (Downloads page), in
a download's track list overflow and in Now Playing's overflow (one song, no download needed),
not in the favourites' menu; the files come from a second download of the AAC stream, so a song
need not be downloaded first.

My defaults for the export, to be confirmed:

10. "Save to device" in a download's menu, a favourite's menu and Now Playing's menu; for a
    download, every track; a track not downloaded yet is fetched first.
11. Path: `shared/music/BBMusic/<Artist>/<Album>/<NN> <Title>.<ext>`, names cleaned of `/\:*?"<>|`;
    a file already there is skipped.
12. The engine writes the files (it has `access_shared` through the app's bar), on the
    downloader thread after the downloads, with a progress event; the Music app's indexer picks
    them up by itself (to check in the gate).
13. Exported files are the user's: removing a download or a favourite never deletes them.

## Order of work

1. Part 1 engine (store step 3, commands, downloader shared with favourites), engine tests.
2. Part 1 UI (album/playlist actions, Downloads page, Library entry), 9 languages.
3. The gate on a phone, then Part 2 in the format it allows.

## Part 1 as built (2026-12-03)

- Engine: `engine/src/store/downloads_store.*` (schema step 3), `engine/src/engine/downloads.cpp`
  (`downloads`, `download`, `download_tracks`, the `download` event with `track` when one of its
  songs completes), the favourites' downloader shared (`favorites.cpp`: `wanted()`,
  `keep_update()`, `done_`), `library.cpp`'s TV reader split into `tv_page`/`tv_page_more`.
  `EngineOptions::lists` is the tests' seam. Tests: `engine/tests/store/downloads_store_test.cpp`,
  `engine/tests/engine/downloads_test.cpp` (no complete download there: the fake source bypasses
  the cache).
- When the kept tracks fill the cache (less than 16 MB left), the first track that does not fit
  empties the downloader's queue: without that, every other one was fetched whole and dropped, at
  every start. A bigger cap, or a favourite or download removed, queues them again.
- UI: `AlbumPage.qml` (Download / Remove Download on the bar, Refresh Download in the overflow for
  a playlist, "Downloading: 12 of 30" under the header), `DownloadsPage.qml` (Library →
  Downloads), `FavoritesPage.qml` with `downloadId` lists one download. `ic_download.png` from
  `scripts/gen-icons.py`.
- On the Mac with the network, 2026-12-03: "Homework (25th Anniversary Edition)" (30 songs) read
  in 0.3 s and whole in 71 s; a 32-video playlist of hour-long mixes read in 0.2 s, filled the
  256 MB cache after two of them, the third did not fit and "the cache is full, 29 tracks wait
  for room" stopped the rest; after a restart the album was 30/30 from the store and the
  playlist's removal answered `on:false`. An artist answered `bad_request`.

## Part 2 as built (2026-12-03)

- Engine: `save` `{id}` / `{item}` and the `save` event (`engine/src/engine/save.cpp`, a thread of
  its own), `resolve(…, Want::Aac)` (itag 140 with a direct url only), `media/m4a_tags.cpp`
  (durations in `mvhd`/`tkhd`/`mdhd`/`mehd`, `udta/meta/ilst` with title, artist, album, album
  artist, track number, cover). `--music DIR` for the host. The engine does not exit while a save
  is queued (saves are not resumed at the next start, downloads are). Album artist of an album
  save: the artist most of its tracks name (the download's subtitle is "Album • 1998").
- On the Mac, 2026-12-03: "Homework (25th Anniversary Edition)", 30 songs, 157 MB, saved in 75 s;
  ffprobe reads 328.75 s for "04 Da Funk" (all three durations agree), the tags, a 544 px JPEG
  cover; ffmpeg decodes with no error. The tagger ran 7 M fuzzed inputs with no crash.
- UI: "Save to Music" (Downloads row menu, a download's list overflow, Now Playing overflow).
- Pause / Resume (2026-12-03): `download {id, paused}`, stored (schema step 4), stops the song in flight; Downloads page busy-row menu; a progress bar on rows still fetching.

## Names in the UI (2026-12-03)

The user: "download should be "make available offline" and "Save to music" should be "Download"". So the
UI says Make Available Offline / Remove from Offline / Pause, Resume, Refresh Offline, and the Library page
"Offline", for Part 1; Download for Part 2 (the album/playlist overflow, album and artist song rows, a
download's row menu and list, Now Playing). The protocol keeps `download` (offline) and `save` (the file).
`save {id}` reads an album or a playlist that is not offline, as `download` does.

## Untested on Cascades

All of Part 1's UI: the actions' titles changing on the bar, the head row's line, the Downloads
page, the download's list and its Remove (which pops the page from a reply handler), the
translations. On the engine side: the account's playlists (Liked Music) through the TV client.
