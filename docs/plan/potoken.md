# BBMusic plan: PO tokens through a JS engine in the engine

Written 2026-12-19. Not started. The user chose this route that day as the next step after the
403 fallback ("save the jsengine route as the nextone"); nothing here is built or tested.

## Why

Without a PO token ("proof of origin", what YouTube's BotGuard script computes inside a real
player) the engine depends on one client, VISIONOS, the only one that still streams whole songs
without one. Measured on 2026-12-19 from the Mac with the Python probes in `tools/gates/`:

- VISIONOS: direct urls and SABR both deliver a whole song.
- ANDROID_VR, IOS, ANDROID: about 1 MB, then nothing (the direct url answers 403, SABR reports
  stream protection status 2), also from a fresh /player answer started mid-song.
- TV, TV_DOWNGRADED, TV_SAMSUNG, TV_SIMPLY, anonymous or with the OAuth token: no formats
  ("The page needs to be reloaded", or the bot check).
- Some users get `dash: bytes …: http 403` on VISIONOS' direct urls. 1.0.6 moves such a track
  to the answer's SABR url (`engine/src/stream/fallback_source.*`). Whether that is enough for
  them is not known: no log from them yet.

Start this only if a log shows SABR refused or stalled for them too, or when VISIONOS stops
working without a token.

## The route

A JS engine linked into `bbmusicd` (QuickJS is the candidate: C, small, no JIT), running what
SmartTube runs in V8 (`MediaServiceCore`, `app/potokennp2/generators/PoTokenV8.kt`, its
`assets/potokennp2/v8/` polyfill and bootstrap, and `app/nsigsolver/` for the player script):

1. BotGuard: fetch the challenge, run its script, exchange the result for an integrity token,
   mint a token bound to the visitor data (streams) or the video id (/player). It lasts hours:
   once per session.
2. The player script (`base.js`), for the "n" value of every stream url and the signature
   timestamp: the web and TV clients need both, a token alone is not enough.
3. A web or TV client in `engine/src/stream/clients.cpp` that sends the token in /player and in
   SABR's StreamerContext, tried when VISIONOS fails.

The two routes not taken: a Cascades `WebView` on the phone (BB10's WebKit is from 2014), and a
token server off the phone (every user would depend on a server; SmartTube dropped its own).

## Gates before any engine code

1. On the Mac: QuickJS with SmartTube's polyfill mints a token, and a WEB or TV /player answer
   with it plays a whole song past 1 MB. If BotGuard refuses the faked DOM, stop here.
2. Solving "n" for the current player script in QuickJS, on the Mac.
3. On the Q10: QuickJS cross-built in the `bbmusic-build` image, the time and memory of both
   scripts (the player script is megabytes; the Q10 is the slow phone).

## Open

- Which client: WEB_REMIX, MWEB or TVHTML5 (SmartTube's default is TV, which also takes the
  sign-in). Decided by gate 1.
- How often the scripts change and what breaks when they do: SmartTube's log shows fixes to this
  part every few weeks.
- Licence of what is ported from SmartTube (MediaServiceCore is MIT since 2026-10-23).

## Looked at and not usable: MorpheApp/PotHelper (2026-12-22)

An Android app that mints PO tokens offline for patched YouTube apps, in place of Google Play services'
`potokens` service. The minting is all in `libpot.so` (19 kB for armeabi-v7a), which is closed: stripped,
Android-only (JNI, bionic), and its README says it may not be linked or distributed with GPLv3 code, which
BBMusic is. The Java around it only encrypts (AES-GCM) and wraps what the library returns. It needs
Android 8 (`minSdk 26`), so it cannot run beside BBMusic on BB10's Android 4.3 runtime either. Its tokens
are for the Android client, not VISIONOS, web or TV. The route above stands.
