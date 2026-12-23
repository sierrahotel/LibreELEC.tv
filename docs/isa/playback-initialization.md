# Retired .13 experiment — excluded from the active build

Revision 14 restores revision 12 behavior and removes the coordinated Kodi/ISA
initialization experiment. Revision 13 is preserved in Git, including its public
access build correction:

- [Canonical complete experiment](https://github.com/sierrahotel/LibreELEC.tv/commit/be1a5b9c2971d744cd4670196a4eb7b938ee2a5a)
- [Matched staging bundle](https://github.com/sierrahotel/LibreElec-dev/tree/26e273147c4bed8cc15b9735764fc00c5ae11f58/broker-v4-routing/ISA)

The experiment overlapped playback init requests correctly but did not show an
overall latency benefit in the supplied runs. Maintaining private Kodi/ISA
coordination is not justified by the current evidence. Future manifest locking
and connection work will proceed independently from the revision 12 baseline.

The material below is the historical .13 implementation record. Its patches,
protocol header and experiment-only tests are absent from the active build.
Do not stage the historical patches into the current package.

---

# Playback initialization overlap: ISA 21.5.26.13

Build with `kodi-900.11-playback-init-plan.patch` and ISA patch
`908-playback-initialization-plan.patch`. A new Kodi image and ISA package are
needed to enable this optimization. Build both from the canonical v4 branch:

```sh
PROJECT=RPi DEVICE=RPi4 ARCH=aarch64 make image
PROJECT=RPi DEVICE=RPi4 ARCH=aarch64 scripts/create_addon inputstream.adaptive
```

Install the image and `inputstream.adaptive-21.5.26.13.zip`, then restart Kodi.
Clean rebuild both affected packages when reusing a previously patched work tree.
The broker is unchanged. Older preparation scripts still stage obsolete ISA
revisions; use the canonical package or matched staging bundle.

## Why Kodi participates

Kodi's `OpenDefaultStreams` opens video synchronously before choosing/opening
audio. ISA cannot know Kodi's language, saved-track, stereo or audio-description
choice in advance. Kodi now evaluates its existing video/audio preference filters
for the intended first candidates and sends a bounded hint before either reader
opens. Actual opening, audio re-evaluation, failure fallbacks, codec creation and
subtitle decisions retain the original loops and order. Video-only, audio-only,
missing tracks, non-demux tracks and different-demux pairs receive no pair hint.
No subtitle prefetch is added.

A hint names intended candidates, not an unconditional final selection. If an
open fails or audio preferences resolve differently after video setup, an unused
init response can have been fetched. The ordinary fallback still opens its
actual chosen track; unused transfers are cancelled/joined after audio opening.
This optimization therefore does not promise zero speculative bytes on failure.

## Private fork protocol and compatibility

The add-on C ABI and callback-table layout are unchanged. This matched fork
uses capability bit `1u << 30` as an explicit opt-in to a private protocol over
the existing `enable_stream` callback. This is not an upstream Kodi API.
Maintain the byte-identical `PlaybackInitPlan.h` constants/sender in Kodi and ISA.
If upstream assigns this bit or changes the callback, review/remove the extension
before rebasing rather than treating it as standardized behavior.

| Notification | Meaning |
| --- | --- |
| `CANCEL` (-2147483003), false | Cancel/join unused original responses and reset transaction |
| `BEGIN` (-2147483001), true | Reset and collect a new pair |
| Positive video ID then audio ID, true | Record intended stream IDs without enabling readers |
| `COMMIT` (-2147483002), true | Validate the whole pair, then start eligible original HTTP requests |

Kodi sends this sequence only if the add-on advertises the bit and has the
callback. Old ISA/other add-ons see no private notifications. ISA .13 with older
Kodi receives no planning transaction and retains serial playback init fetching.
Ordinary positive `enable_stream` calls outside a transaction retain their prior
behavior. No SDK version bump or binary callback-table extension is required.
The internal Kodi demux virtuals must be built together in the Kodi image.

## Eligibility, ownership and bounds

ISA validates period-qualified IDs, video/audio order, non-included streams,
no active readers and no already-enabled tracks before starting either request.
Partial, duplicate, oversized, stale, unknown or mistyped pairs are rejected.
A repeated commit does not create another request. Period rebuild resets the plan.

The original `PrefetchInitialization` transport handles each request: DASH MP4
SegmentTemplate with a timeline and explicit init, HTTP(S), no managed or implicit
cookie workflow, captured URL/headers/route, at most 256 KiB queued per response
with backpressure and one consumer. Unsupported requests keep their serial path.
At most two playback init jobs exist; metadata startup jobs have already left
their earlier scope. This is separate from the .12 existing media workers.
There is no retained/reusable response cache and no third startup request worker.

The normal `start_stream` initialization download consumes its own planned
response only when the complete request context still matches; a changed context
cancels/joins it before replacement. Existing cancellation, stop flag, original
response failure and Kodi VFS blocking-call limitations still apply. Descriptor
parsing, CDM calls, init consumption and PTS/anchor changes stay on their original
reader/session path. Patch 907's selected first-media priming is unchanged.

## Evidence, validation and limits

The .12 debug captures showed sequential playback initialization GETs taking
roughly 0.37–0.40 seconds each. Overlapping them may remove about one such wait;
provider/network conditions determine the actual saving. No .13 target timing
is claimed before playback captures are supplied.

21 new native cases compile the actual `CSession::PlanInitialization` method and
shared production protocol/sender with stream/service doubles. They cover
old-host/add-on behavior, audio-description IDs, video/audio-only cases, unopened
reader state, stale/invalid/duplicate/extra IDs, stream types, included streams,
repeated commits, cancellation and replacement. They pass natively and under
ASan/UBSan (leak checking disabled in this traced executor). These tests do not
run Kodi's full preference filters or instantiate actual Kodi readers.

The existing 33 original-request transport cases (including real local HTTP
barriers, single-origin-fetch counts and cancellation), 21 first-media worker
cases, 19 anchor and 17 record cases pass: 111 native cases total. Session.cpp
and main.cpp compile to native objects with the real Kodi SDK/pinned headers.
The nine ISA patches and the new Kodi patch apply cleanly and reproduce their
edited sources. Full Kodi compilation, full addon linking and Pi/CDM/provider
playback remain target validation; the new Kodi translation units were not
compiled in the available partial build environment.

## Target checks

Compare the same Channel 5 and Channel 4 starts with debug enabled. Expect
`Playback init: planned intended video/audio pair`, followed by both real-track
`Startup init: network started` lines before either synchronous reader waits.
Normal playback init consumers should report `original response delivered`.
Then verify the unchanged `First media: queued segment` pair and shared anchors.

Test ordinary audio and audio description, saved/preferred languages, manual
quality changes, subtitles, video-only/audio-only media, HLS/direct Kayo, failed
track fallback, stop during an init response, repeated starts and period changes.
Check old Kodi/new ISA and new Kodi/old ISA combinations retain serial behavior.
Measure ISA-to-OnAVStarted and whole channel-selection startup separately.

## Kodi build correction

The initial 900.11 publication placed `CDVDDemux::PlanStreams` in the protected
section. The target build correctly rejected VideoPlayer's calls through the
base demux pointer. The corrected 900.11 patch puts this entry point in the public
section, alongside the public stream-opening interface. ISA stays at .13; its
code and the wire protocol are unchanged. Replace the existing 900.11 patch
rather than applying another copy. Clean/rebuild Kodi so the corrected patch is
applied to fresh source; resume image packaging with the corrected checkout.

`run-kodi-plan-access.py --source /path/to/patched/Kodi` compiles the complete
production CDVDDemux class with unrelated type declarations supplied as doubles.
It calls all three planning sites through a base pointer and verifies virtual
dispatch. With `--compare-ref` set to the original broken patched source commit,
the compiler must reproduce the protected-access error first. Both checks pass.
This catches the reported failure; it is not a full Kodi translation-unit build.
