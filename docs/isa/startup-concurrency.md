# Bounded DASH startup downloads: revisions 11–12

Revision 12 additionally [primes selected playback media](first-media-priming.md)
on the existing workers. This is separate from the temporary metadata window.

The current patch 906 replaces the revision-9/10 byte-cache trial. Patches 903
(record reuse), 904 (comments) and 905 (shared live-start anchor) remain active.
The canonical build input remains the LibreELEC.tv ISA package; LibreElec-dev
contains a matched staging snapshot. No broker code or settings change is needed.

## Scope and sequence

Some DASH manifests require temporary MP4 probes before the session can finish
initialization. `CSession::InitializeDRM` identifies those already-required probes
on the session thread. When at least two candidates exist, it creates a
`StartupWindow<CStream>` holding at most two original init requests. Candidates
use the normal chooser; this does not request every available rendition.

Only HTTP transport runs ahead on the job workers. Playlist/chooser operations,
container parsing, metadata extraction and supported CDM/license setup retain
their existing sequential session-thread path. Releasing a consumed probe starts
the next candidate, allowing remaining HTTP work to overlap normal setup waits.
Each original response belongs to one probe and is consumed once. Later Kodi
playback streams open through their ordinary path and may fetch their own init.
This first step does not parallelize Kodi's later video/audio OpenStream calls.

## Eligibility and request identity

Planning is limited to DASH, missing manifest initialization metadata, no custom
license-data override, an uninitialized record, a supported track type and an
explicit MP4 initialization segment with SegmentTemplate and an existing
timeline. Other formats, SIDX discovery and single-candidate cases use the normal
serial path. ISA internal-cookie management or reported implicit Kodi cookies
also bypass ahead-of-consumer fetching to preserve known ordering dependencies.
Kodi's cookie query observes a pooled handle, not an inventory of every handle;
provider behavior still needs target verification.

The request snapshots the resolved URL/query, merged explicit headers (including
Range) and broker route. Workers own their CUrl and touch no playlist or CDM
objects. Before consuming the response, AdaptiveStream compares the snapshot
with its actual init request. A changed request cancels/joins the planned job
before the replacement fetch. Explicit auth/cookie values are preserved in the
request; new startup diagnostics do not log them.

This is progressive delivery of an original HTTP response, not reuse by a later
request. No URL-indexed byte cache, expiry policy, public-directive requirement,
response coalescing or retained body lookup remains. Provider cache restrictions
and one-second freshness are not overridden to make later requests hit a cache.

## Bounds, processing and failures

| Bound | Meaning |
| --- | --- |
| Window | Two original init jobs at most per initialization pass |
| Completed response | Still occupies its slot until the original probe consumes/releases it |
| Staging queue | 256 KiB per job, at most 512 KiB across the window |
| Producer/consumer chunk | At most 32 KiB; original final-chunk flags preserved |
| Large init | Producer blocks for queue space, then continues as the consumer drains it |
| Later request | Independent normal fetch; no completed response can be claimed again |

Queue limits exclude producer/consumer in-flight chunks, CUrl/socket buffers,
headers and normal ISA segment/parser buffers. This is not a whole-process memory
cap. There are at most two additional HTTP job workers; normal stream workers,
manifest updates, broker control, readers and platform/CDM workers still exist.
It is not a two-thread limit for Kodi or ISA, nor a broker host thread setting.

Chunks pass through the same OnDataArrived processing and stream notifications
as ordinary network input. Actual HTTP transfers use the existing route/broker
accounting. Small init responses retain the normal exclusion from speed
estimation; a completed transfer larger than 512 KiB can update the chooser from
its real network speed, never handoff-consumption speed.

A job failure or incomplete body returns failure to its original probe. It does
not append a second fetch onto a partially filled init buffer. Cancellation
wakes blocked producer/consumer queues. Destruction cancels and joins unconsumed
jobs before stream state is freed. Local-relay multi polling observes both the
playback stop flag and the individual job's cancellation flag. External Kodi VFS
calls remain blocking until Kodi returns; this update cannot interrupt a VFS
call already in progress. Check stop latency on the Pi as well as startup.

## Validation and diagnostics

33 cases compile the actual StartupDownload/StartupWindow and LoopbackTransfer.
They cover bounded queues/window lifetime, one-time consumption, immutable
request context, out-of-order completion, failures and cancellation. A real
local HTTP server requires two requests to arrive concurrently and verifies
exactly one request for each consumer. Its responses advertise max-age=1 without
public permission; original response delivery works without a cache-policy
exception. A stalled response verifies individual local-relay cancellation.

All 33 passed natively and under AddressSanitizer/UndefinedBehaviorSanitizer
(leak checking disabled in this traced executor). The 19 anchor and 17 record
regressions passed. The four edited production .cpp components compile to native
objects against actual Kodi SDK, pinned ISA headers and Bento4 1.6.0-641-3-Omega
headers. Seven-patch clean application and exact changed-source comparison pass.
This is not a complete linked addon, Raspberry Pi build or provider/CDM test.

```sh
python3 tools/isa-startup/run-startup-download.py --source /path/to/patched/ISA
ASAN_OPTIONS=detect_leaks=0 python3 tools/isa-startup/run-startup-download.py \
  --source /path/to/patched/ISA --sanitize
```

Debug messages are prefixed with the probe's AS identifier and `Startup init:`:
`queued original request`, `network started`, `network complete`, and
`original response delivered`. Failure/cancellation, unavailable worker and
changed-request cases have corresponding messages. Compare the network start
and completion times of different probes, not just the later delivery time.
The retired `Initialization reuse:` messages should no longer appear.

Remove the two retired patch files when manually copying this package over an
older staged checkout, then perform a clean ISA source rebuild. Install
`inputstream.adaptive-21.5.26.12.zip` and restart Kodi. Capture Channel 5, Channel
4/More4 and directly routed Kayo with unchanged settings. Check overlapping
probe requests, expected request counts, quality changes, audio/subtitle changes,
period/ad transitions, stop/restart, multiple clients and continued alignment.
End-to-end startup savings must be measured; local tests do not establish a
provider-specific timing improvement. The earlier estimate for byte-cache
savings is not a measured result of this concurrency change.
