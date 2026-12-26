# Drag seeking and progressive disk cache

> **Historical note (2026-12-27):** the C PCM player, `cloud-player.pcm`, minimp3/dr_flac and R25.7 fallback were removed; current playback uses the PlayerService bridge. This page is retained as a design record.

The player previews time while dragging and submits one seek on release. A
track change or cancelled gesture discards the gesture; seeking preserves pause.

The worker keeps one HTTPS handle. Missing data at the decoder's requested byte
offset takes priority over the earlier sequential download. Completed 64 KiB
blocks are reusable; a fixed 1 KiB availability bitmap covers the 512 MiB limit.
Only flushed full blocks (or the complete final short block) become readable.
`.state` retains the contiguous-prefix contract for older readers. `.ranges`
records available blocks and `.request` holds the latest decoder demand. Sidecars
are atomically replaced and cleaned up with their owned stream.

Every response must be HTTP 206 with the exact requested Content-Range and total
length. A CDN that ignores Range is rejected rather than writing duplicate data.
TLS verification, the CDN host allowlist and account entitlement checks remain in
force. Account cookies are not sent to the audio CDN.

FLAC uses dr_flac's seek table/binary search with range-aware reads. MP3 uses a
validated Xing/Info TOC or constant-rate header mapping, with decoder preroll.
MP3 TOC/bitrate positioning is approximate at frame boundaries; streams without
a usable index/recognized constant-rate prefix retain sequential decoding.
The mapping is invalidated when a later MP3 frame contradicts constant bitrate.

After serving the target and remaining tail, the worker fills earlier gaps.
The full file is then reread in bounded blocks and checked against the source
MD5 in file order. Only status=1 can enter offline cache; playing a sought tail
does not make the skipped prefix a complete file. Playback can end at that tail
without waiting for all skipped data. If the stream is stopped first, its
incomplete cache is discarded. Next-song prefetch yields during buffering and
can resume when the current decoded position has a fully available tail.

Compressed data stays on disk. This does not increase network throughput; a
connection below the source bitrate will still buffer. FAT-backed file growth
can also delay a distant seek and needs hardware timing validation.

Tests: `test_stream_ranges.py` exercises bitmap bounds, hole rejection, newest
demand, CBR/Xing mapping, exact FLAC target PCM and block reuse. `test_range_http.py`
uses a local TLS server and the production downloader for preemption, gap filling
and rejection of ignored/malformed ranges. `tst_seek.qml` covers dragging, click,
clamping, track-change cancellation and paused seeking.

This change is local only pending device acceptance. The unrelated failed EXE
candidate must not be reused to install it; see FIRMWARE_UPDATER.md.

## 2026-12-10 delivery candidate

Freshly rebuilt launcher, UI, cloud-music and cloud-player are packaged together
in `ZX300-Remix-Firmware-0.5.6-seek-candidate.exe`, using the recovery-aware
schema-2 updater and a new transaction id. This candidate binds and preserves
the earlier failed transaction; it does not reuse or modify the failed package.
The five range/TLS/decoder tests and all 121 QML tests passed again. This is still
a local candidate pending full recovery boot and real CDN/device acceptance;
building it does not change the installed player. Seek support follows the
current Remix MP3/FLAC streaming backend, not an unimplemented native Sony
streaming adapter. The normal Sony Bluetooth route still requires completed
cached tracks.
