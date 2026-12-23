# Rust-Lite for NetEase playback and browsing

The default launcher policy gives the playing track priority over periodic
offline copies and speculative downloads. It can reduce the number of seamless
transitions when memory or bandwidth is tight. Set `ZX300_RUST_LITE=0` explicitly for a C-only diagnostic build.

With the normal native cloud build prerequisites, a Rust compiler with the
`armv7-unknown-linux-gnueabihf` target, and GNU readelf, run from the repository root

```sh
NATIVE_CLOUD_OUT="$PWD/build/r1" sh tools/build_native_cloud.sh
# Or, with the full first-install prerequisites from docs/BUILD.md
FIRST_NATIVE_OUT="$PWD/build/r1-first" sh scripts/build_first_install_native.sh
```

Both paths use `tools/native-cloud/build_launcher.sh`. Use a separate
output directory per configuration. Each Rust build runs the host policy
tests and checks the ARM launcher and `rust-lite/smoke` in its output directory for glibc requirements above 2.23 and dynamic
libgcc. Run the smoke binary on the target to check the C ABI before deploying
the launcher. It prints `RUST_ARM_SMOKE_OK` on success. No installer changes
are needed to build or run the host tests. CI runs the C service with the Rust
library and tests the ARM interface under QEMU. The CI cross compiler uses
the runner's sysroot. Deployment still requires the ZX300 toolchain, ABI
checks and separate device verification.

## Behavior

- The launcher samples `/proc/meminfo` at most once per two seconds during
  background work. The first valid sample uses the normal pressure threshold.
  After low memory is observed, a higher threshold is required to resume. Missing
  `MemFree` blocks work. Older kernels can omit `MemAvailable`, in which case
  the estimate uses free memory plus half of clean reclaimable cache.
- Under pressure, skip new periodic copies and cancel unfinished prefetches.
  Keep completed tracks available for handoff even while playback is buffering.
  Give a just-completed track priority over the next download. Explicit stop and track change
  still try to save completed audio.
- Start one prefetch when the current track is verified and its producer
  has exited, or during the last quarter (up to 30 seconds) with enough
  playable audio. The C service checks the contiguous reserve (10 seconds
  and 256 KiB) or a confirmed complete tail after seeking. Serialize saves.
- Use the same sample with a separate threshold for new playlist downloads,
  thumbnails and companion requests. Pause below 22 MiB available or 10 MiB
  free. Resume at 32 MiB available and 12 MiB free. Prefetch follows these
  limits and also defers new downloads during heavy writeback. The higher
  48/64 MiB thresholds govern periodic copies. The batch keeps its cursor, finishes
  in-flight writes and releases its idle wake lock. Sampling failure blocks
  new work without changing the last valid low-memory latch.
- Browsing thumbnails have an additional download limit. On older kernels
  count free RAM plus three quarters of clean inactive file cache. Below
  38 MiB, space starts at least four seconds apart until 42 MiB is available.
  Below 26 MiB, pause starts until 32 MiB is available. Existing downloads
  can finish. This limit does not delay reading a local cover, downloading
  lyrics or fetching artwork requested by playback or playlist caching.
  Only one cover downloader runs at a time across these paths. A verified
  thumbnail also satisfies a queued request for the same track.

## Application memory

The default Rust build compresses individual JSON records in the disposable
`/tmp/zx300-native-cloud/cached.index` using independent
[LZ4 blocks](https://github.com/lz4/lz4/blob/dev/doc/lz4_Block_format.md)
with a fixed schema dictionary. The dictionary contains no library content.
Tag 0 and a two-byte little-endian JSON length mark v1. Change the tag if
the dictionary changes. An ordinary line starts with `{`. Records longer
than 1024 bytes or without savings stay plain. The C diagnostic build writes
plain records. Rebuild the temporary catalog when changing builds.

The same offset table supports arbitrary playback and scrolling. A request
reads at most 32 records and 32 KiB of stored data. The expanded payload
also stays within 32 KiB. The playback queue accepts a complete window or
keeps the old one. The launcher retains neither buffer between requests.
Audio files, cover files, lyrics and permanent metadata keep their formats.

NetEase clients first fetch a full `status`. If the response advertises
`statusDelta=1`, the next poll may acknowledge each of the last command
and lyric revisions independently. The server omits only unchanged fields.
The initial read, recovery after a failed poll and older clients use a full
response. Audio control and volume updates continue during memory pressure.

The Rust build also advertises `queueRevision` and `queueCount` on full
snapshots. A client holding that queue can request
`pulse/<command>/<lyrics>/<queue>` through the same private service.
Playback and cache counters are written into one fixed buffer. The client
restores the current song by index and verifies its ID. A changed queue is
sent again, including after a catalog window moves. The client must request
full status after a timeout, a lost revision or an identity mismatch.
Only display metadata can be reused for up to two seconds. A new play,
queue edit or different producer path invalidates it. A missing sidecar
is retried on the next poll. This does not affect audio verification.

For normal LRC files, Rust sorts at most 768 cues without heap allocation.
Each cue packs milliseconds and a UTF-16 line offset in one exact integer.
The player renders one line and creates the full row model only on the
lyrics page. The original LRC stays available to handle larger inputs and
unrecognized syntax. Analysis reports use bounded integer array writers
while retaining the existing FFT, PCM and display pipelines.

The stream reader checks the producer's first progress line in a 32-byte
window. Healthy playback may space progress reads by 100 or 200 ms.
Decoder events, seek, buffering, producer exit and final publication
checks keep their original cadence. A byte count alone never commits audio.
The catalog worker serializes normal rows into a 1025-byte scratch buffer
and falls back to cJSON for larger records.

For the default Rust build, build both the launcher and `cloud-music`
to apply the cover header checks on download and display. The dedicated
art budget controls QML decoding independently of the audio reserve.
The cached browser reuses seven complete row components even on the
firmware's older Qt. Catalog pages occupy stable slots (three for the list,
twelve for Wave). A hit updates a numeric recency stamp in place. An idle
thumbnail poll reads visible rows only and cannot fetch additional catalog
pages. A single health timeout freezes new admissions, while a second
timeout, a dark screen or critical pressure unloads the images. Off-screen
artwork can be unloaded without retiring the row. The fallback C build
retains the older file checks and protocol.

For FLAC, the player keeps at most 4096 seek points and bounds decoder heap
allocations to 4 MiB plus 128 KiB. Larger optional tables use frame search
without editing the file. Seeking through a sparse network stream may then
require more reads. Wired stereo uses one 512-frame buffer. Mono expansion
and multichannel downmix reuse the same storage.

## Tempo parity

The analyzer copies the latest 800 onset values into chronological lag order
once per snapshot. It reuses prefix energies across the 71 candidate lags.
The scratch space is fixed (under 5 KiB for samples and energies), with no
heap allocation, retained buffer, threads or calls from the audio callback.
The C implementation remains the reference. `test_tempo.c` tests 600 inputs,
including ring wrap, partial history, silence, noise and periodic impulses.
CI checks the results on the host and ARM/QEMU. Timing is informational.

## Swap at startup

The normal build never touches swap. A Sony 2.02 player reported scheduling
while atomic in `zram_slot_free_notify` and a nested panic during boot. The
zram fixture and initialization worker have been removed; do not enable
zram or swap on this platform. Rust memory policy never adds swap to available
RAM.

## Host integration test

On Linux, with the repository's pinned audio test dependencies, run

```sh
python3 scripts/prepare_audio_test_deps.py
src=tools/native-cloud/rust-lite
rustc --edition=2021 --test "$src/policy.rs" -o build/policy-test
build/policy-test
rustc --edition=2021 --crate-type staticlib -C panic=abort -C opt-level=s "$src/policy.rs" -o build/libpolicy.a
cc -std=c11 -O1 -DZX300_RUST_LITE -Ibuild/audio-test-deps tools/native-cloud/test_prefetch.c \
    build/audio-test-deps/cJSON.c build/audio-test-deps/qrcodegen.c "$src/eh_abort.c" \
    build/libpolicy.a -Wl,--gc-sections -ldl -lpthread -lm -lrt -o build/test-prefetch-lite
build/test-prefetch-lite
```
