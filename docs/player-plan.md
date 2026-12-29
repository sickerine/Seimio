# The player: plan and references

The goal (from the user, 2026-11-17): a complete player. Audio and subtitle selectors whose active choice
becomes the default for the genre (anime, everything else), turning either off (saved too), subtitle
delay in 0.1 s steps saved per file, a stream switcher sheet, an episode row that peeks below the
player, intro and outro skip, usable seeking, micro-animations, and no wasted bytes, memory or frames.
Track logic comes from established players, not invented.

## What the TV gives us

LG's media server (uMediaClient) reports, per stream (sourceInfo):
- audio: language ("en", "ja") and codec per track, in container order. No titles, no default or forced
  flags.
- subtitles: only text tracks (ASS/SRT), language only. PGS isn't listed. Five English tracks of
  different kinds (Signs & Songs, Dialogue, No Honorifics) look identical.
It has setSubtitleEnable/Sync/Source and its own (plain) text rendering, setAudioMute, selectTrack.

So track names, flags, fonts, chapters and the subtitle events come from the file itself.

## Where the track logic comes from

Nothing in the selection is our own rule; each part is taken from a player or library that does it at
scale, and checked against its current source:
- Language codes and matching: mpv `misc/language.c` (`mp_match_lang`: ISO 639-1 and both 639-2 forms
  are one language, BCP 47 subtags narrow it), ported line for line, with mpv's code table. ffmpeg's
  `libavformat/avlanguage.c` and Kodi's `LangCodeExpander` hold the same 639-1/639-2 B/T equivalences.
- Languages from track titles ("Japanese (Original)", "日本語"): Unicode CLDR names through Qt's
  `QLocale`, the data ICU and every browser use.
- Which track plays: mpv `player/loadfile.c` (`select_default_track`, `compare_track`) with its default
  options. Kodi (`StreamUtils::CompareAudioPreference`) and Jellyfin (`MediaStreamSelector`) rank the
  same way, language first; none of them treats a commentary track specially, so neither do we.
- Signs and songs against dialogue: mpv-sub-select's default rules (CogentRedTester/mpv-sub-select).
- Online subtitles' languages: OpenSubtitles' own table (`export_languages.php`); anime episodes to IMDb
  through Stremio's Kitsu addon (as Torrentio maps them); anime or not through Fribb's anime-lists (the
  community mapping Kometa and Jellyfin plugins use, held by the app: `native/src/mappings.h`).
- Image subtitles: ffmpeg's `pgssubdec.c` and `dvdsubdec.c`; MP4 text and edit lists: ffmpeg's `mov.c`.

How the players that handle every format match a chosen language to a track (current source, read
2026-11-17), and what we took:

| Player | Codes made equal | Regional tags | Undetermined tracks | From names |
|---|---|---|---|---|
| mpv (`misc/language.c`) | 639-1, 639-2 B and T | scored: exact > fewer extra subtags | no match | no |
| Media3/ExoPlayer (`DefaultTrackSelector.getFormatLanguageScore`, `Util.normalizeLanguageCode`) | 639-1, 639-2, legacy tags | scored: exact 4, subset 3, main language 2 | 1 when allowed | no |
| VLC (`src/input/es_out.c`, `vlc_find_iso639`) | 639-1, 639-2 B and T | ignored | no match | English names ("Japanese") |
| Kodi (`StreamUtils::CompareAudioPreference`, `CLanguageTag`) | 639-1, 639-2 | matched by tag | no match | no |
| Jellyfin (`MediaStreamSelector`) | 639-2 strings | ignored | ordered after matches | no |

All agree on the core: every form of a language's code is the same language, and a match outranks
the file's default flag. We port mpv's scoring, which Media3's equals in effect, and add what files in
the wild need and no single one does: a track tagged `und` takes its language from its title, by code
in capitals or by name, as VLC reads names, extended to native names ("日本語") through CLDR.

## Design

1. Track engine (C++, Seimio.Data `tracks.h`)
   - Language matching: mpv `misc/language.c` (`mp_match_lang`, the ISO 639-1/639-2 B/T table,
     BCP 47 subtags). A track whose tag is missing or `und` takes its language from its title: codes
     as mpv reads them from file names, and language names from Qt's CLDR data
     (`QLocale::languageToString`, `nativeLanguageName`).
   - Choosing tracks: mpv `player/loadfile.c` `select_default_track` + `compare_track`, with mpv's
     defaults (`subs-fallback=default`, `subs-fallback-forced=yes`, `subs-with-matching-audio=yes`).
     Jellyfin's `MediaStreamSelector` agrees on ordering (default > untagged > forced).
   - Preferences: per genre { audio: lang | "off", subs: lang | "off" }, the default, written only by Set
     default in a list's hold menu (marked with a pin there). Picking a track plays it for that file;
     a fallback pick is never saved. Subtitle delay per file (infohash + file).
2. Subtitle tee (C++, port of stremio-webos `service/ass-tee.js`, `mkv-subs.js`, `mkv-cut.js`)
   - A local HTTP server the LG player loads from; each Range is fetched once upstream, written to the
     player, and fed to a streaming Matroska parser that copies only subtitle blocks (tracks, flags,
     attachments/fonts, chapters, ASS/SRT events; zlib-inflated).
   - The player's view hides the Attachments element (LG reads fonts at ~5 MB/s before the first frame),
     rewriting Segment size, SeekHead and Cues.
   - Read-ahead capped (8 MB a connection, fetched 4 MB at a time) so memory stays bounded.
   - libass (`SubtitleLayer`) draws the chosen track over the video, with the delay.
3. Player UI: transport, seeking that queues one seek, Audio and Subtitles menus (+ Off, delay),
   stream sheet (switch keeps the position), episode row (Down), skip intro/outro (stremio-webos
   `service/skip-timestamps.js`: AniSkip, IntroDB, TheIntroDB, chapter names).
4. Measure every route on the TV, iterate.

## Status

- [x] 1 track engine (tracks.h, tools/tests/tst_tracks.qml)
- [x] 2 tee (tee.h: server and Matroska parser; subtitle_layer.h: libass fed by the tee). Verified on
  the TV with [Salieri] Demon Slayer S3E9: 7 subtitle tracks, 35 fonts, chapters, ASS drawn.
- [x] PGS (pgs.h, ffmpeg's pgssubdec): checked against a UHD remux's English track on the Mac and on
  the TV (YTS 2160p BluRay, 18 tracks). Only a window around the reading position is kept: about
  130 MB for the whole app with 18 tracks, steady over minutes and seeks.
- [x] MP4 text subtitles (tx3g, `Mp4Subs` in tee.h): moov anywhere (an Apple WEB-DL keeps it at the
  end, behind a 3.8 MB free box). Verified on the TV with Dexter S2E3 MP4-BTM.
- [x] VobSub (vobsub.h, ffmpeg's dvdsubdec): verified on the Mac and the TV (Tigole's Shawshank).
- [x] mkv-cut (`MkvCut` in tee.h): the player gets the file without its Attachments; the tee reads the
  fonts on its own. An anime episode with 12 fonts went from 5.0 s to 1.4 s from load to the first
  frame; seeking works on the rewritten Cues.
- [x] External subtitles: Stremio's OpenSubtitles addon (`opensubtitles-v3.strem.io`), up to three per
  language, listed after the file's own and downloaded only when chosen. No default flag, so one plays
  only when its language is the chosen one, and the file's own wins a tie. OpenSubtitles' four codes
  outside ISO 639 (its `export_languages.php`) map to BCP 47. The addon knows only IMDb ids: an anime's
  Kitsu episode is mapped to its IMDb season and episode by Stremio's Kitsu addon (its meta lists
  `imdbSeason`/`imdbEpisode` per episode, as Torrentio uses them).
- [x] 3 UI (overlay, menus, sheet, episode row, skip from chapters and from AniSkip, IntroDB,
  TheIntroDB). Verified on the TV: a stream switch resumes where it was, an episode from the row plays,
  an addon subtitle downloads and draws, delay steps 0.1 s and comes back with the file, audio Off sticks.
- [x] 4 performance. The finish line, all measured on the TV with `tools/check.sh`: every tour within
  its frame budget; no GUI stall over 100 ms and at most two over 50 ms in any tour (a heartbeat,
  apart from the TV's slow swaps over video); memory bounded (about 130 MB with a UHD remux's 18 PGS
  tracks, steady over minutes and seeks); a Matroska anime episode starting in about 1.4 s. Entering
  the player and the streams page stalled 50-65 ms building stream rows; rows are now made
  asynchronously, and neither stalls. What's left under the video (late frames during overlay
  animations) is the TV's compositor, measured with our code idle.
- [x] Skip times for anime: Kitsu's API answers 406 to a plain JSON Accept header, so AniSkip was never
  reached; skip.h now asks for JSON:API. Demon Slayer S3E9 (no chapters) gets its OP and ED on the TV.
