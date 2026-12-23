# Selected first-media priming: revision 21.5.26.12

Patch 907 starts selected DASH video/audio media downloads before a reader can
wait for its first sample. The .11 two-request metadata-probe window remains
unchanged. This step adds no threads, HTTP-body cache, broker changes, or shorter
playback buffers. Playback init GETs and broader manifest-update refactoring
remain separate work; this change targets the subsequent media-request sequence.

## Evidence and intended effect

In the first supplied .11 Channel 5 start, the first video media request began at
14:21:27.242 and audio at 14:21:29.150, a 1.908-second gap. Kodi reported AV start
at 14:21:30.247. The ordinary reader startup path can begin one track's network
read before reaching the other track. Priming schedules the already-required
media downloads first, so their existing workers can overlap HTTP waits.
The whole gap is not necessarily recoverable, and no new provider-specific
saving is claimed until target captures establish it.

## Selection, ownership and eligibility

`CSession::GetNextSample` first visits enabled streams whose first-media gate is
pending. Only readers that exist, are ready, are not at EOS and have no async
sample operation running can request priming. Unselected language/audio tracks
are not fetched by this pass. Selected audio description follows the selected
audio path. Subtitles keep their existing ordinary fetching behavior.

`AdaptiveStream::PrimeFirstMedia` is restricted to DASH MP4 SegmentTemplate
streams with an initialized worker and exactly the completed initialization
buffer at the front of the queue. HLS, other containers, initialization fixation,
stopped streams, already-active media downloads and invalid/end-of-timeline
segments retain the normal path. Fewer applicable conditions mean a no-op,
not another speculative fetch.

The existing stream worker owns the download. The main/session thread copies
the next segment descriptor into one unused buffer slot after initialization
and wakes that worker. Its existing URL construction, headers, route, retry,
byte accounting and speed measurement are used. No response is handed to a
second request or retained for reuse. No new buffer/thread pool is introduced.
The existing per-stream buffering maximum and the metadata window's separate
limits remain unchanged; there is no global two-thread limit on Kodi/ISA.

## Preserving the reader state

The priming operation does not consume initialization bytes, rotate slot zero,
advance the byte position, change the current playlist segment, alter PTS
origins or notify a segment transition. The first transition also preserves
the ordinary startup rendition-choice timing; priming cannot cause an early
quality promotion merely because a media slot is already present.
`ensureSegment` still performs those operations when the reader reaches the end of initialization. The queued media
buffer then becomes the reader's next buffer through the existing path.

A short acknowledgement waits for the worker to claim the new buffer descriptor,
not for the HTTP response. This avoids racing the reader's buffer rotation with
worker bookkeeping. It holds no reader-buffer mutex while waiting. Both track
requests can start even if neither body is available yet. Container parsing and
CDM operations remain in their existing sequence.

A session-thread one-shot gate resets on `start_stream` and clears when priming
is complete or no longer applicable. Ordinary steady playback therefore adds
no extra future polling or repeated priming work beyond a quick gate check.
Normal worker retries and stop handling remain responsible for the download.

## Busy work and cancellation

Download-lock acquisition is opportunistic. Manifest-update acquisition uses a
new nonblocking `TreeUpdateThread::try_lock`: if an update is already fetching
or merging, priming defers instead of waiting behind that network operation.
This does not change the updater's existing critical section or relax its
playlist synchronization. A later sample pass or the ordinary read path can
proceed normally.

The bookkeeping acknowledgement observes worker/playback stop with a 25 ms
fallback check. Existing download cancellation and transport limitations still
apply. In particular, an external Kodi VFS call already in progress may block
until Kodi returns; first-media priming does not introduce a new cancellation
mechanism for those calls.

## Validation

21 native cases use the actual AdaptiveStream constructor, startup, worker,
read, ensureSegment, buffer and timeline implementations. Only HTTP delivery
and unrelated configuration/logging/filesystem services are test doubles.
Coverage includes two-worker startup before either response body is available,
partial init reads, unchanged init/timing/current-segment state, nonzero segment
anchors, first/next segment order, observer notifications, no duplicate priming,
normal demand-driven reads, unsupported/subtitle paths, busy worker/update locks,
retry after a transport error, stopping an in-flight request and comparison of
first/following rendition-choice timing against ordinary playback.

All 21 passed natively and under AddressSanitizer/UndefinedBehaviorSanitizer
(leak checking disabled in this traced executor). Existing 33 original-request
transport, 19 live-anchor and 17 record-reuse cases passed: 90 native cases total.
Session.cpp, AdaptiveStream.cpp and AdaptiveTree.cpp compile to native objects
against the actual Kodi SDK and pinned ISA/Bento4 headers. The eight-patch stack
applies cleanly and reconstructs the changed source. This is not a full linked
addon build, a real MP4/CDM playback test or execution on a Pi.

```sh
python3 tools/isa-startup/run-first-media.py \
  --source /path/to/patched/ISA \
  --kodi-include /path/to/kodi/xbmc/addons/kodi-dev-kit/include \
  --bento-include /path/to/bento/include
```

Add `--sanitize` for ASan/UBSan and, where tracing prevents LeakSanitizer,
`ASAN_OPTIONS=detect_leaks=0`. The runner needs C++17, pthreads, pkg-config and
libcurl, the Kodi SDK and an include directory containing `bento4/Ap4.h`.
It is intended for a complete patched ISA source checkout.

## Target verification

Perform a clean ISA rebuild, install `inputstream.adaptive-21.5.26.12.zip` and
restart Kodi. With debug enabled, look for each selected track's
`[AS-N] First media: queued segment ... on existing worker` message, then compare
its first media HTTP open with the other track. Compare identical channels and
settings, including repeat runs, and measure inputstream-to-AV startup. Test
Channel 5, Channel 4/More4, direct Kayo, selected audio description, subtitles,
quality/language changes, stop/restart, seek and period/ad transitions.
Confirm normal alignment, request counts, cancellation and continuing playback;
no target timing improvement is assumed from the controlled-delivery tests.
