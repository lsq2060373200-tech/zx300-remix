# NetEase → Walkman PlayerService integration

当前参考配置的安装入口、组件去向和完整 overlay 见
[当前配置安装资料](../../docs/CURRENT_INSTALL.md) 与
[AI 更新指南](../../Agent_Install_Gudie.md)。

## Final working design (installed 2026-12-22)

The cloud UI remains an overlay injected into Sony's Qt Home app
`HgrmMediaPlayerApp`. Instead of creating a second PlayerService session, the
stock app's own PlayerService controller (the owner of the single SoundService
`Music` track) is reused.

Installed paths:

- `/system/vendor/rockbox-zx300/libzx300_player_bridge.so`
- `/system/vendor/rockbox-zx300/hgrm-bridge-launch.sh`
- `/system/vendor/sony/bin/HgrmMediaPlayerApp.appcfg`:
  `command: /system/vendor/rockbox-zx300/hgrm-bridge-launch.sh`
- `/system/vendor/rockbox-zx300/network/cloud-player` (protocol helper)
- `/system/vendor/rockbox-zx300/network/cloud-player.pcm` (original fallback)
- `/data/player-bridge-guard/{enabled,attempted,healthy,launch.log,bridge.log}`

The stock Home continues to run as Home. The bridge is preloaded into it and
interposes:

- `PlayController::SetTrackSequence` to remember the stock queue;
- `OnPlayTimeUpdated` / `OnPlayStatusUpdated` to observe progress;
- `ChangePlayState` to block the stock QML state machine from pausing the
  bridge-owned playback;
- the bridge socket `/tmp/zx300-walkman-player.sock` (`TAKEOVER <path>`,
  `PAUSE 0|1`, `SEEK <ms>`, `STATUS`, `RESTORE`).

On takeover, the stock queue and position are saved, the new NetEase track is
set on the same stock controller, and playback runs through Sony's main
PlayerService/SoundService. On stop/end, the stock queue is restored paused at
its previous position. No SoundService settings (DSEE/equalizer/voice
options) are touched.

The external `cloud-player` helper translates the existing NetEase parent
protocol (`pause/seek/volume/stop/pause-confirm` and JSON progress) to the
bridge. If the bridge socket is absent it falls back to `cloud-player.pcm`, so
normal cloud playback is preserved when the bridge is disabled.

## Health / rollback

The launcher wrapper has a boot guard:

- `attempted` + missing `healthy` on the next boot sets `failed` and skips
  `LD_PRELOAD`, restoring the stock launch path.
- A healthy bridge boot writes `healthy`; the next boot removes it, attempts
  the bridge again, and the bridge rewrites it after the target controller is
  captured and the socket is listening.

A failure therefore costs at most one boot cycle; it no longer causes an
unbounded reboot loop. `failed` is sticky until manually cleared.

## Verification (2026-12-22)

- Online NetEase song id `3463351609`, real stream
  `/contents/.astrapod-zx300/cloud/stream-3463351609-1231.mp3`:
  `bridge=OK cur=7000 total=228153 cloud=1`; cloud status reported
  `savedAccount=true`, `sourceQuality=exhigh`, and the player process used the
  bridge helper.
- Manual protocol test: pause/ack, seek while playing, resume, progress, and
  stop/restore all passed.
- `RESTORE` puts the stock queue back at its saved position, paused.
- WiFi UI and daily recommendations remain functional (daily worker returned
  31 rows; WiFi connected after reboot).
- Reboot persistence: `healthy` was rewritten on two consecutive boots and the
  bridge socket was listening in the stock Home process.

## Build and install (host)

These commands use placeholder paths. Provide the target device's matching
Sony headers/libraries and ARM toolchain; do not borrow them from another
device. On MSYS2, set `MSYS2_ARG_CONV_EXCL="-Wl,-rpath"` for the command so the
Android RUNPATH is not rewritten as a Windows path.

```sh
SRC=/path/to/zx300-remix
OUT=/path/to/current-build
SONY_SYSROOT=/path/to/device-sysroot
SONY_LIBS=/path/to/device-sony-libs
ALSA=/opt/zx300-toolchain/alsa/usr
CXX=/opt/zx300-toolchain/bin/zx300-g++

# Bridge library, loaded into the stock HgrmMediaPlayerApp.
"$CXX" -std=c++17 -O2 -fPIC -shared \
  -I"$SRC/tools/native-cloud" -I"$SRC/tools/player-bridge" \
  "$SRC/tools/player-bridge/zx300_player_bridge.cpp" \
  -L"$SONY_SYSROOT/lib" -L"$SONY_LIBS" \
  -lPlayerServiceClient -lPlayerServiceClientUtil -lpstcore -ljson \
  -lc++ -lcxxrt -lpthread -ldl \
  -Wl,-rpath,/system/vendor/sony/lib:/system/lib \
  -o "$OUT/libzx300_player_bridge.so"

# Protocol helper; installed as network/cloud-player.
"$CXX" -std=c++17 -O2 \
  -I"$ALSA/include" \
  "$SRC/tools/player-bridge/bridge_player.cpp" \
  -L"$SONY_SYSROOT/lib" -L"$SONY_LIBS" -L"$ALSA/lib" \
  -lasound -lc++ -lcxxrt -lpthread -ldl \
  -Wl,-rpath,/system/vendor/sony/lib:/system/lib \
  -o "$OUT/cloud-player"
```

Install destinations for the current overlay:

- `$OUT/libzx300_player_bridge.so` → `/system/vendor/rockbox-zx300/libzx300_player_bridge.so`
- `$OUT/cloud-player` → `/system/vendor/rockbox-zx300/network/cloud-player`
- `hgrm-bridge-launch.sh` → `/system/vendor/rockbox-zx300/hgrm-bridge-launch.sh`

`tools/build_native_cloud.sh` still builds the old C `cloud-player`; install that
output as `/system/vendor/rockbox-zx300/network/cloud-player.pcm` fallback, not
as `network/cloud-player`. The bridge helper (above) is the current entry.

Control utility: `zx300_bridge_ctl.c` compiled with `zx300-gcc` to
`bridge-ctl`; useful for diagnostics only.

Historical capture-only/hook-test sources are kept as
`zx300_player_bridge_capture.cpp` and `zx300_player_hooktest.cpp`.

## 2026-12-22 follow-up

### Local-download playback

The public offline cache key is `.../cloud/offline/<id>.mp3`, but with
`NETEASE_MUSIC_ROOT` the actual audio is published into the Walkman library.
`bridge_player` now reads the state record (`<bytes> <bytes> 1`,
`<published name>`, `RX3`, `<folder>`) and resolves `i:...` to
`/contents/MUSIC/...` and `sd:...` to `/contents_ext/MUSIC/...` before the
bridge takes over. Verified with cached id `2723200402`: the log resolved
`/contents/MUSIC/NetEase/波动卡带MoodyCassette - 五月街道的长日漫游.flac`
and the stock controller played it (`cur=8000 total=190058`).

### Stock Walkman sound effects

The cloud effect page no longer talks to the old R25.7 local DSEE worker. The
in-process bridge now owns an `EffectCtrlDmp` instance and serves the old
`127.0.0.1:18756` endpoints with stock Walkman state:
`/r256-status`, `/r256-dsee`, `/r256-direct`, `/r256-fx`, `/r256-type`, `/r256-eq`.

- DSEE HX Custom on/off and modes 0..4 (`标准/女声/男声/打击乐/弦乐`)
- Dynamic Normalizer
- EQ10Band (`SelectUsingEq(Eq10Band)` is selected when enabling; QML ±10 dB is
  converted to the service's half-dB units)
- DC Phase Linearizer and its six A/B filters
- Vinyl Processor and its four characters
- The separate DSEE AI filter is still not available on this mod; DSEE HX
  Custom's five types follow the stock enum (`标准/女声/男声/打击乐/弦乐`).
  Clear Phase was already absent from the page.

At this point the endpoints edited the live service. The profile split below
supersedes that: they now edit a cloud profile, apply it only when NetEase owns
the controller, and `/r256-raw` reads back the live service. Verified by
setting and reading back all six effects, DSEE modes 3/4, DC type 5, Vinyl
type 1 and EQ band 5.

### Progressive online streaming

`bridge_player` no longer waits for `.state` to become complete for a
`cloud/stream-*` file. When the producer is still running and has published
enough data, it starts a loopback HTTP server over the growing file and gives
the stock PlayerService a URL (`/stream.mp3` or `/stream.flac`). The HTTP
server sends available bytes, blocks and polls until more bytes arrive, and
supports Range requests. Format is selected from the `.quality` JSON (or file
magic): NetEase lossless can be FLAC even though the temporary path ends
`.mp3`, so both URL extension and Content-Type use the real format. Startup
waits for roughly six seconds of audio (or 256 KiB), capped at 2 MiB.

Verified:

- Online lossless track id `3463351609`: received `655360` of `23823540`
  bytes, `br=835373`, URL `/stream.flac`; stock bridge progressed
  3 s → 9 s → 14 s while the file was still incomplete.
- A controlled growing-file test wrote 4 MiB of an 11,086,770-byte MP3, started
  playback, then appended the rest: the stock bridge advanced 2 s → 5 s before
  append and 11 s after it.

The helper now links `-lpthread` because the streaming server uses a thread
per HTTP connection.

### Catalog / lossless artwork under memory pressure

The player has two artwork paths. Normal queues use the large `fullArt` image;
catalog-backed queues (local downloads, daily, playlists, favorite albums) and
lossless streams set `boundedArtwork` and use `CloudCatalogCover`. The latter
is deliberately gated by the bridge's `analysis-health` response: its source
was `pressure<2 ? targetArt : ""`, and `coverBudget()` returns null when
`pressure==2`.

On 2026-12-22 at 20:52 the device reported `{"pressure":2,"cpu":12}` with only
about 15 MB free while native `artState=ready` and `/art/2723200402` returned
44,261 valid JPEG bytes. That combination hid the player cover for exactly the
catalog and lossless paths, while the audio itself played.

`NativeCloud.qml` now always loads `targetArt`; under pressure 2 it decodes at
160 px instead of 240 px (and no longer 480 px). The memory-heavy
`CloudAlbumWash` shader is no longer disabled by `catalogCover.pressure>=2`:
it only needs a 16x16 cover texture, and it is required for the jacket and the
lower player area to appear together. The jacket is hidden until both the image
and wash are ready. The player budget is capped at 240 px, list thumbnails at
96 px (low-memory tier 80 px), and the source is capped on older launchers too.
Memory pressure had returned to 0 after later boots, but the fallback remains
in place.

### Separate NetEase and Walkman effect profiles

The bridge now keeps two persistent effect snapshots and applies them on
source changes:

- `/data/player-bridge-guard/fx-stock` — the Walkman profile
- `/data/player-bridge-guard/fx-cloud` — the NetEase profile
- `/data/player-bridge-guard/fx-cloud-active` — crash-recovery marker

Fields: DSEE (custom/generic/mode), Dynamic Normalizer, EQ10Band
(on/selection/10 bands), DC (on/filter type), Vinyl (on/type), Tone Control,
Source Direct and ClearAudio+.

- On NetEase takeover the bridge records the live Walkman state, writes the
  marker, and applies the NetEase profile.
- On restoring the stock queue it records the live NetEase state, restores the
  Walkman profile, and removes the marker.
- If the marker survives a crash/reboot, `fx_boot_recover()` restores the
  Walkman profile.
- Cloud-mode enables force Tone Control, Source Direct and ClearAudio+ off so
  the six exposed effects are not bypassed; the stock snapshot restores those
  switches.
- `/r256-status` returns the NetEase profile. `/r256-raw` is a diagnostic that
  reads the live service. Effect mutations only touch the live service while
  the bridge is in cloud mode; otherwise they edit the stored NetEase profile.

profiles are stored separately. The effect page's DSEE HX on/off and types,

Verified sequence:

   others off).
2. Playing a cached NetEase track applied the cloud profile to the live
   effect service (`/r256-raw` showed the cloud values); closing restored the
   stock profile.
3. Enabling DSEE reset its stored mode to the previous value. `fx_apply_service`
   now writes the mode setters after the enable flags; a repeated test showed
   the live service reading back DSEE mode 2, and restoring still returned the
   stock state.

DSEE/DN/EQ/DC/Vinyl off, cloud inactive and the stock queue restored. The
cloud profile is user-editable; the stock profile is refreshed from the live
service at each NetEase takeover.


