# Changelog

## 1.0.8 (2026-12-23)

### FIXED
- Songs that failed at once with "webm: bad element header at 0" now play. YouTube has some songs only
  as AAC, and the app could play only Opus. They seek, stay in the song cache and can be made available
  offline like the others.

## 1.0.7 (2026-12-23)

### NEW
- **Save Logs** in Settings, under "Report a problem": puts the app's two logs in Documents/BBMusic, to
  attach to an email when something does not work. They show what you searched for and played; your
  account's name, photo and sign-in code are blanked, and nothing is sent by itself.

### FIXED
- Songs that stopped after about a minute ("http 403", or "sabr: segment 7: not received"). YouTube
  gives each start of the app an anonymous id, and with about one id in three it cut every song short.
  The app now asks in a way that is not cut, and takes another id if it still happens. The change made
  for this in 1.0.6 did not help and is gone.
- "Download" (copying into Music) recovers from the same refusal.
- When YouTube asks the app to start a song's stream again (SABR's reload request), the app now answers
  with the token it was given, instead of giving the song up.
- The log names the app's real version.

## 1.0.6 (2026-12-19)

### FIXED
- A song no longer stops with "http 403" when YouTube refuses its stream address: the app carries
  on through YouTube's other way of streaming the same song (SABR), and uses it directly for the
  next hour. Copying a song into Music ("Download") still needs the direct address.

### CHANGED
- The app identifies itself to YouTube Music with the current web and TV client versions.

## 1.0.5 (2026-12-08)

### NEW
- **Up next** in Now Playing, as in the stock player: tap the artwork to see the queue with a volume
  slider above it. Tap a song to play it, or hold it for Play Next, Add to Favorites, Make Available
  Offline and Remove. The artwork and the scrubber stay at the bottom; tap the artwork to go back.

## 1.0.4 (2026-12-06)

### FIXED
- The app no longer freezes while a large playlist (hundreds of songs) loads its covers; the engine
  kept playing but the screen stopped answering for up to half a minute.
- Writing the app's log no longer holds up the screen on a busy phone.

## 1.0.3

### NEW
- **Lyrics** in Now Playing: synced lyrics follow the song, a tap on a line jumps to it, and Sync
  brings the view back to the current line after you scroll.
- **Docked Mode**: a full-screen player with large artwork, big controls and lyrics on demand. It
  opens by itself on an external display (HDMI or Miracast) or from Now Playing's menu, and keeps
  the screen awake.
- **Make Available Offline**: keep an album, a playlist or a single song in the app to play without
  a connection. Pause, resume or stop it, and follow its progress on the new Offline page (Library).
  Offline songs carry an icon on their row and in Now Playing.
- **Download**: save an album, a playlist or a song into Music/BBMusic as tagged `.m4a` files (title,
  artist, album, track number, cover) for the stock Music app. Albums go under their artist,
  playlists in their own folder. Downloads can be stopped, and songs already in Music are counted
  first so only the missing ones are copied.
- **music.youtube.com links** open in BBMusic: a song plays with its radio; an album, playlist,
  artist or search opens in the app.
- Settings, "When the app closes": choose whether a paused song stays ready to resume from the
  headset or the overlay after you close the app.
- Swipe down on Now Playing to close it.

### IMPROVED
- The engine closes with the app when nothing is playing, instead of staying in the background.
- Faster start: the engine answers about 2.5 s sooner on phones with many saved covers.
- Now Playing opens at once and loads its details afterwards.
- Song rows look like the system's own lists and show the offline icon before the time.
- Docked Mode fits the Q10 and the Classic: smaller text, the current lyric line centred.
- The mini-player strip on the Passport is smaller.
- Favorites are a plain list again; use Make Available Offline to keep songs on the phone.
- When YouTube asks to confirm you are not a bot, one message says "Please sign in to continue."
- The engine uses OpenSSL in place of wolfSSL, and the app and engine are built for the
  processor's NEON instructions.

### FIXED
- The Classic's Back key closes Now Playing instead of sending the app to the background.
- BBMusic no longer takes the media keys every time it starts with a saved queue.
- Opening an album, the queue or a shelf from Now Playing no longer crashes once the player has
  closed.
