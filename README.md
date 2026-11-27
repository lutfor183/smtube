# SMTube

SMTube is a small YouTube browser for [SMPlayer](https://smplayer.info).
This branch replaces the old Tonvid web page with a native, lightweight
YouTube data backend. It keeps the Qt/C++ application and uses SMPlayer for
all playback.

The application does **not** embed a browser, WebEngine, WebKit, Chromium,
Electron, Node.js or a Python runtime. Network requests are made with
`QNetworkAccessManager`; responses are parsed with Qt JSON.

## Original architecture

The upstream application was a small Qt WebKit wrapper:

* `BrowserWindow` embedded `MyWebView` and loaded `http://www.tonvid.com/`.
* `Sites` supplied the Tonvid home and `search.php?q=...` URLs.
* Links were intercepted by `MyWebPage`; YouTube links were handed to the
  configured external player. If the player could not handle streaming URLs,
  `RetrieveYoutubeUrl` used an external yt-dlp binary as a fallback.
* Thumbnails, titles, durations, channels and results were rendered by the
  Tonvid web page, not by native widgets.
* Playlists and search suggestions were features of the Tonvid page.
* The build used qmake and, depending on the Qt version, Qt 4 or Qt 5 WebKit.

Tonvid is no longer used. The old WebKit sources remain in the tree for
historical reference but are excluded from `src/smtube.pro`.

## Current architecture

| Component | Responsibility |
|---|---|
| `src/youtubeurl.*` | Classifies video, Shorts, `youtu.be`, playlist and Mix URLs. |
| `src/youtubeclient.*` | Asynchronous InnerTube/autocomplete requests, cancellation, timeouts and small caches. |
| `src/youtubeparser.*` | Defensive parsing of search, playlist, Mix, related-video, continuation and suggestion responses. |
| `src/youtubeitem.h` | Normalized video/playlist item and page structures. |
| `src/thumbnailcache.*` | Visible-item thumbnail loading, four parallel requests, bounded memory cache. |
| `src/videolistdelegate.*` | Native thumbnail/title/channel/metadata list rendering. |
| `src/browserwindow.*` | Search box, completer, results list, history, playback actions and settings. |

Playback still goes through the existing `Players` class. The configured
players are preserved; the first available player is used, as in upstream
SMTube. The default SMPlayer entry has streaming-site support, so SMTube passes
it a normal YouTube URL and lets SMPlayer's yt-dlp integration resolve the
stream. SMTube no longer invokes yt-dlp itself: if a player does not declare
video-site support, SMTube reports that instead of adding another external
dependency.

## YouTube endpoints used

All requests are anonymous. No cookies, account credentials, session tokens or
API key are sent.

### Autocomplete

```
GET https://suggestqueries.google.com/complete/search
    ?client=firefox&ds=yt&hl=<language>&q=<query>
```

The `client=firefox` form returns ordinary JSON; the parser also accepts the
JSONP form used by `client=youtube`. Requests are debounced by 250 ms, stale
requests are aborted, and the last 200 queries are cached in memory.

### Search

```
POST https://www.youtube.com/youtubei/v1/search
Content-Type: application/json

{
  "context": { "client": {
      "clientName": "WEB",
      "clientVersion": "2.20240101.00.00",
      "hl": "en", "gl": "US",
      "visitorData": "..."
  }},
  "query": "cricket"
}
```

Additional pages send `{"continuation": "<token>"}`. The anonymous WEB client
works without an API key. `visitorData` is copied from `responseContext` and
reused, but it is not an account identifier.

### Ordinary playlists

```
POST https://www.youtube.com/youtubei/v1/browse
{ "context": ..., "browseId": "VL<playlist-id>" }
```

Both older `playlistVideoRenderer` items and newer `lockupViewModel` items are
parsed. Continuations are read from either `continuationItemRenderer` or
`continuationItemViewModel`, so the change from renderer to view-model
responses does not break paging.

### Mixes and related videos

```
POST https://www.youtube.com/youtubei/v1/next
{ "context": ..., "videoId": "<seed>", "playlistId": "RD...", "isAudioOnly": false }

POST https://www.youtube.com/youtubei/v1/next
{ "context": ..., "videoId": "<video>" }        // related videos
```

`browse` with a bare `VLRD...` id is rejected by YouTube, so Mix discovery uses
`next`. Queue items come from `playlistPanelVideoRenderer`; related videos come
from `lockupViewModel` entries. Additional Mix entries are obtained by
re-requesting `next` with the last known video as the new seed and merging only
new ids.

## Personalised home page

SMTube keeps a small local profile at `~/.config/smtube/profile.json` (or the
configured config directory). It records:

* recent search terms, most recent first, deduplicated;
* the first page of results for each recent search;
* recently played video metadata.

The home page merges "Recently played" items and results from the three most
recent interests. It loads from disk immediately and does not contact YouTube
unless the top interest's cached section is older than 12 hours. In that case
it makes **one** search request when Home is opened; there is no polling or
background refresh. `F5` forces a refresh. A failed refresh is backed off for
30 minutes so opening Home repeatedly in a bad network does not retry-storm
YouTube, and the cached home page stays visible.

Autocomplete merges matching recent searches with YouTube's suggestions, so
common past queries appear instantly without an extra request.

Delete `profile.json` to reset personalisation. No account, login or cookie is
used; this is local behaviour based only on your usage of this application.

## Behaviour

### Search and autocomplete

* Typing shows native YouTube suggestions in a `QCompleter` popup.
* Up/Down selects suggestions, Enter searches, Escape closes the popup.
* Enter in the search box searches; pasted YouTube URLs are recognised.
* Results show thumbnails, title, channel, duration, views and upload date when
  YouTube provides them, plus playlist/Mix badges.
* Enter or double-click plays a selected video. The Playback menu adds
  "Play from here (queue)", "Show related videos" and "Start a Mix".
* Pagination happens at the bottom of the list and through the **Load more**
  button. Playlist pages are loaded 100 entries at a time.

### Playlists and Mixes

* Playlist pages preserve YouTube's returned order.
* Opening a `watch?v=...&list=PL...` URL displays the playlist and highlights
  the selected video.
* "Play all" writes the displayed entries, in order, to a small local M3U file
  and passes that file to SMPlayer. SMPlayer therefore receives exactly the
  queue SMTube shows, including the extended Mix entries.
* "Play from here (queue)" builds the same M3U starting at the selected row.
* A Mix (`RD...`, `RDAMVM...`, etc.) is loaded through the queue endpoint.
  "More from this Mix" extends it from the last entry and suppresses duplicate
  ids.

A Mix is a dynamically generated recommendation queue, not a fixed playlist.
YouTube initially returns about 25 entries and later windows can repeat, change
or regenerate. SMTube therefore cannot promise an identical or unlimited queue.
Mix playback is not handed to SMPlayer as a dynamic `list=RD...` URL, because
yt-dlp may resolve only part of that queue. Instead SMTube writes the currently
loaded Mix entries to `~/.cache/smtube/queue.m3u` and passes that file to
SMPlayer, so the SMPlayer playlist matches the Mix shown in SMTube. Entries not
yet loaded must be fetched with "More from this Mix" first.

## URL recognition

Supported forms include:

```
https://www.youtube.com/watch?v=VIDEO
https://youtu.be/VIDEO
https://www.youtube.com/shorts/VIDEO
https://www.youtube.com/playlist?list=PLAYLIST
https://www.youtube.com/watch?v=VIDEO&list=PLAYLIST
https://www.youtube.com/watch?v=VIDEO&list=RD...
https://www.youtube.com/playlist?list=RD...
```

A `v` parameter is only treated as an independent video when no playlist
parameter is present. Ordinary playlists and generated `RD...` Mixes remain
distinct. A Mix URL without a `v` parameter derives its seed from the last 11
characters of the `RD...` id when possible; otherwise the UI explains that the
Mix cannot be loaded.

## Reliability

* Every request has a 15-second timeout.
* HTTP errors, rate limiting (429), malformed JSON, empty results and
  continuation failures produce status messages; existing results are kept.
* New searches and navigation abort obsolete content and autocomplete
  requests.
* Thumbnails are loaded only for visible rows, at most four at a time, with a
  12 MiB in-memory cache and a failed-URL set.
* No retry loops, background polling or persistent database are used.
* No cookies are stored or sent.

## Prebuilt binary

A Linux x86_64 build is attached to the fork release:

<https://github.com/lutfor183/smtube/releases>

## Build on Ubuntu / Zorin OS

```sh
sudo apt install build-essential qtbase5-dev qt5-qmake qttools5-dev-tools
git clone https://github.com/smplayer-dev/smtube.git
cd smtube
make
```

Run:

```sh
./src/smtube
```

Install:

```sh
sudo make install PREFIX=/usr
```

User-local installation without root (used for this working copy):

```sh
mkdir -p ~/.local/bin ~/.local/share/applications ~/.local/share/icons/hicolor
install -m 755 src/smtube ~/.local/bin/smtube
install -m 644 smtube.desktop ~/.local/share/applications/smtube.desktop
for s in 16 32 48 64 128 256; do
  install -D -m 644 icons/smtube_${s}.png \
    ~/.local/share/icons/hicolor/${s}x${s}/apps/smtube.png
done
```

An out-of-source build is also supported:

```sh
mkdir build && cd build
qmake ../src/smtube.pro
make -j"$(nproc)"
```

SMPlayer must be installed and its yt-dlp support configured. SMTube itself
needs only Qt 5 Core/Gui/Network/Widgets and does not invoke yt-dlp directly.
No WebKit, WebEngine, Chromium or other browser package is required.

## Tests

The repository contains isolated tests:

```sh
tests/run-tests.sh
```

This builds and runs:

* `tests/profile_test.cpp` - local interest profile, home merge/dedupe, reason
  labels, TTL and JSON persistence (no network).
* `tests/parser_test.cpp` - URL parsing, suggestion JSON/JSONP, search,
  playlist, Mix and continuation fixtures (no network).
* `tests/youtube_cli.cpp` - live autocomplete, search, paging, non-English
  search, playlist paging, Mix discovery/extension, related videos and error
  handling.
* `tests/gui_test.cpp` - the real `BrowserWindow` under the offscreen Qt
  platform: suggestions, search, paging, playlist paging, Mix extension,
  related videos, Back, memory growth and playback URL arguments. It uses
  `tests/fake-player/smplayer` so no real player is launched.

The tests make live anonymous requests to YouTube. Results vary with region,
time and YouTube changes. For a timeout check, point
`./youtube_cli --failure <port> timeout` at a local socket that accepts but does
not answer.

### Results observed during development

* Parser fixtures: all checks passed.
* Live checks: search, autocomplete, non-English search, playlist paging,
  Mix discovery/extension, related videos and continuations passed.
* GUI checks: all passed, including suggestions, Escape/Down keyboard handling,
  `youtu.be` and Shorts URL normalisation, playlist paging and Mix extension;
  search latency was about 1.0-1.6 s including network, playlist first page
  about 0.7-1.1 s.
* Network failure: immediate "Network error: Proxy connection refused".
* Timeout: "The request timed out" after about 14-15 s.
* Repeated-search RSS growth: about 5-10 MB after six searches (bounded
  thumbnail cache; no unbounded result cache).
* Personalized home from cache: 38-43 items displayed in about 0-1 ms in the
  GUI test. `strace` recorded **zero** internet connections when opening the
  fresh Home page; a stale profile triggered one refresh request and failed
  refreshes are throttled for 30 minutes.
* Idle home window: about 39 MB RSS under Qt's offscreen platform; a loaded
  search was about 51 MB. No child browser processes were started.
* The stripped executable is about 467 KB; all Qt libraries are shared system
  libraries already required by the desktop.

Actual audio/video playback was not forced in the automated test environment.
The exact command lines SMTube passes to SMPlayer were verified with a stub
player, and the corresponding playlist and Mix URLs were verified with
`yt-dlp --flat-playlist`. Manual playback should be checked on the target
desktop.

## Known limitations and maintenance risks

* InnerTube is not a public, stable API. Client versions, renderer names and
  continuation layouts can change. The parser intentionally accepts several
  known shapes and reports errors rather than crashing.
* Requests are anonymous; recommendations and results are not personalised.
  Adding sign-in would require cookies/OAuth and has privacy and security
  costs, so it is intentionally left out.
* Age-restricted, private, deleted, members-only or region-blocked videos are
  reported by YouTube or by SMPlayer/yt-dlp; SMTube does not bypass them.
* Mix queues are moving recommendation windows. "More" can return duplicates
  (filtered) or different recommendations over time.
* Playlist browsing is limited to the entries YouTube exposes for the selected
  playlist; use "Load more" before "Play all" if you want a longer queue.
* The M3U queue contains the entries currently loaded in SMTube, not entries
  that YouTube has not yet returned through continuation.
* Some search results omit duration, views or upload date (for example live
  streams); the UI simply omits those fields.
* Thumbnails are memory-only and are not persisted across restarts.
* Home recommendations are derived from local search history and cached result
  pages, not from a signed-in YouTube recommendation model. A section can be up
  to 12 hours old; `F5` refreshes it with one request.
* Home caches the first result page for each recent interest, so it is a
  lightweight approximation of YouTube's home feed, not a complete replica.
* The new UI strings are not yet translated. Existing translations continue to
  apply to unchanged strings.
* The old WebKit/Tonvid sources and the in-app yt-dlp/CodeDownloader fallback
  have been removed from the tree.
* Mix playback quality and queue length depend on SMPlayer and its yt-dlp
  version.

## Modified and added files

Added:

* `src/youtubeitem.h`
* `src/youtubeurl.h`, `src/youtubeurl.cpp`
* `src/youtubeparser.h`, `src/youtubeparser.cpp`
* `src/youtubeclient.h`, `src/youtubeclient.cpp`
* `src/thumbnailcache.h`, `src/thumbnailcache.cpp`
* `src/userprofile.h`, `src/userprofile.cpp`
* `src/videolistdelegate.h`, `src/videolistdelegate.cpp`
* `tests/profile_test.cpp`, `tests/profile_test.pro`
* `tests/parser_test.cpp`, `tests/parser_test.pro`
* `tests/youtube_cli.cpp`, `tests/youtube_cli.pro`
* `tests/gui_test.cpp`, `tests/gui_test.pro`
* `tests/fake-player/smplayer`
* `tests/run-tests.sh`

Modified:

* `src/browserwindow.h`, `src/browserwindow.cpp` - native UI and navigation.
* `src/smtube.pro` - removed WebKit, yt-dlp fallback and CodeDownloader;
  added the new backend files.
* `src/configdialog.*`, `src/playerdialog.*` - removed the in-app yt-dlp and
  playback-quality controls.
* `README.md`
* `debian-orig/control`, `smtube.spec`, `OBS/Makefile` - Qt 5 dependencies;
  WebKit removed.
* `.gitignore`

Removed:

* `src/mywebview.*`, `src/mywebpage.*`, `src/mycookiejar.*`
* `src/supportedurls.*`, `src/sites.*`, `src/sitedialog.*`
* `src/retrieveyoutubeurl.*`, `src/codedownloader.*`, `src/qt-json/`
