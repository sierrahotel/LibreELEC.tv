# Initialization-response reuse: revision 9

Patch 906 adds bounded raw-response reuse to explicit DASH initialization GETs.
The temporary metadata probe and selected playback reader still initialize their
own containers. A matching completed response lets the later reader avoid a
second HTTP transfer. This is an optimization, not a playback requirement.

## Ownership, identity and limits

`AdaptiveTree::m_initResponses` owns one `InitSegmentCache` for the playback
session. `CSession::InitializePeriod` clears it before metadata probes, including
when protection metadata can be reused. Every request captures the current
cache generation; an old in-flight request cannot insert after a clear. A new
session gets a new tree. Manifest-refresh tree copies start with an empty cache.

| Limit / identity | Behavior |
| --- | --- |
| Retained bodies | At most 16 entries and 2 MiB total per playback tree |
| One body | At most 256 KiB; larger responses download normally |
| Request key | At most 8 KiB of string data |
| Lifetime | At most 10 seconds from completion; shorter server max-age minus Age wins |
| Resource | Full resolved URL/query and effective explicit request headers, including Range |
| Context | Route, transport, period, adaptation-set and representation identities, protection-record index and generation |
| Eviction | Least recently used entries first; expired entries removed on access |

Header names normalize to lowercase; values remain exact. Changed tokens,
headers, byte ranges, routes or representation contexts miss independently.
Equal response lengths do not establish identity. No bodies are shared between
Kodi clients or written to disk. Retained-body limits exclude map/key overhead,
normal stream buffers, in-flight collection buffers and immutable replay handles
that may briefly outlive eviction. Each eligible concurrent transfer can collect
up to 256 KiB before insertion; this is not a process-wide memory cap.

## Eligibility and response policy

Only `DownloadSegment` requests explicitly marked as DASH initialization are
eligible. Caller-vector downloads (including SIDX), media fragments, manifests,
HLS/SmoothStreaming and license/key operations do not enter this cache.

Internal ISA cookie management disables reuse. Local relay requests have no
implicit cookie jar on their direct-libcurl path. For external Kodi VFS requests,
any cookies reported by Kodi's cookie query disable reuse. Explicit Cookie and
Authorization headers remain in the key. Kodi's query observes a pooled handle;
it is not a complete inventory of every concurrent handle's implicit state.
External VFS responses therefore additionally require explicit `public` and
valid `max-age` response directives. This avoids depending on an inferred
implicit-cookie identity. Responses without that declaration download normally.

Storage requires successful EOF, no playback stop and collected bytes matching
the transport's total. Only nonempty 200 responses or 206 responses with an
explicit Range request are considered. The following bypass storage:

- Request `no-cache`, `no-store`, `max-age=0` or `Pragma: no-cache`.
- Response `no-cache`/`no-store`, zero/invalid/expired max-age or invalid Age
  when max-age applies. Duplicate max-age values use the smallest value.
- Any response Vary or Set-Cookie header.
- Content-Encoding other than identity, or mismatched/invalid Content-Length.
- Explicit Expires without supported max-age freshness; HTTP dates are not parsed.

On the local-relay path, absent explicit freshness uses the short ten-second
session-local lifetime. A shorter request max-age also bounds retention.
Failed, cancelled, oversized or disallowed responses still follow the ordinary
transport path. An unsuccessful insertion cannot poison a valid existing entry.
Response-policy decisions are conservative; they may sacrifice a possible hit.

## Processing, concurrency and accounting

`AdaptiveStream::DownloadImpl` collects raw bytes before `OnDataArrived`. A hit
replays immutable bytes in chunks of at most 32 KiB through the same per-stream
processing and buffer notifications. Cancellation and stopped-stream checks
still apply. A reader failure returns failure rather than appending a network
retry onto a partly initialized buffer.

Only cache lookup, eviction and insertion hold the cache mutex. Network I/O and
reader processing run outside it. There are no new workers and no wait for an
in-flight matching fetch: concurrent misses download independently. This avoids
adding cross-track blocking. Shared immutable references keep ongoing replay
valid if another thread clears or evicts the entry.

Hits do not update the representation chooser's network-speed estimate and
transfer no broker bytes. Real misses retain normal network/broker accounting.
Supported CDM authorization and downstream initialization run normally.

## Tests and target verification

83 cases compile the production cache/replay helper. They cover request/context
matching, policy and expiry, byte/entry limits, LRU, immutable ownership,
probe-to-playback replay, cancellation, consumer failure, concurrent access and
period-generation invalidation. All passed natively and under AddressSanitizer
and UndefinedBehaviorSanitizer with leak checking disabled in this traced
executor. Existing 19 anchor and 17 record-reuse regressions also passed.

```sh
python3 tools/isa-startup/run-init-reuse.py --source /path/to/patched/ISA
ASAN_OPTIONS=detect_leaks=0 python3 tools/isa-startup/run-init-reuse.py \
  --source /path/to/patched/ISA --sanitize
```

These tests do not execute Kodi VFS, the full `DownloadImpl` pipeline, a provider,
CDM or Pi playback. The complete seven-patch series was checked on a clean source
subset. A full LibreELEC/Pi addon build remains pending. Install the resulting
`inputstream.adaptive-21.5.26.9.zip`, restart Kodi and capture Channel 4, More4,
Channel 5 and locally routed Kayo starts, followed by quality/audio changes,
period/ad transitions, stop/restart and concurrent clients.

Debug logs report `Initialization reuse: stored`, `hit (N bytes)` or
`not retained (response policy)`. Context/eligibility misses may be silent; count
real init HTTP requests alongside those messages. The expected Channel 5 effect
is one selected-video and one selected-audio init GET instead of two each, when
eligible and within ten seconds. Prior captures suggest roughly **0.8 seconds**
of avoidable transfers, not a measured revision-9 startup saving. Channel 4 and
More4 already normally fetched each selected init once, so their expected gain
from this reuse step is negligible. Roll back to revision 8 to isolate a reuse
regression while retaining the proven shared-anchor fix.
