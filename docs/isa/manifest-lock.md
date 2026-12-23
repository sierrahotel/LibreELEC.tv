# Periodic DASH manifest fetch without blocking readers: ISA 21.5.26.15

Revision 14 restored revision 12 behavior and retired the .13 Kodi/ISA planning
experiment. Revision 15 starts from that restored baseline. It does not use the
private protocol, Kodi patch or response cache. Only ISA changes; no Kodi image
or broker update is required to activate this step.

## Evidence and scope

The .13 Channel 5 capture showed a pending manifest fetch from 19:11:40.651 to
19:11:41.240. Reader-side planning waited from 19:11:40.671 until that fetch ended.
The underlying reader/update lock exists in .12/.14 independently of .13: live
anchor selection and segment transitions can wait behind periodic update HTTP.
The improvement removes that network wait from the protected interval, rather
than deferring refreshes or changing the selected live point.

It applies to periodic DASH updates. Demand-driven DASH updates retain their
synchronous caller/pause scope. HLS and other manifest implementations retain
the existing locked callback path. It does not change connection reuse, request
counts, polling intervals, startup renditions or broker allocation.

## Snapshot, fetch, apply

1. The existing updater waits for reader pauses to drain, then snapshots the
   DASH URL/location, parameters, request headers/validators and clone settings
   under its mutation-exclusion mutex.
2. That same updater releases the mutex for the original HTTP request. The job
   owns a response and request context; it has no live period/representation
   pointers. Readers can use the existing live tree while the request waits.
3. After HTTP returns, the updater waits for reader pauses to drain again and
   reacquires the mutation-exclusion mutex. It parses into the existing isolated
   clone and runs the original timeline/period merge under protection.

The merge body is unchanged apart from receiving response headers as an explicit
parameter. It looks up each representation's current segment at merge time, so
a reader can advance while HTTP is pending. The ordinary merge keeps matching
periods/representations and current-segment identity by PTS.

`TreeUpdateThread::WaitForReaders` rechecks the pause count after acquiring the
actual mutex: a reader may enter between the condition-variable wake and mutex
acquisition. `Resume` holds the condition-variable mutex while removing a pause
and notifying, preventing a lost final-reader wake. These waits remain event
driven; no polling, extra updater/HTTP worker, queue or retained response cache
is introduced. Reader pauses are reentrant update-pause tokens, not mutual
exclusion locks between readers; that existing distinction remains.

The job belongs to the one periodic worker. Tree teardown joins that worker
before destroying its owner. HTTP receives the existing playback-stop flag;
failed HTTP, invalid parsing and stop-before-merge leave live timelines and
response validators unchanged. Stop also wakes an updater waiting for reader
pauses, even if those pauses remain held. Existing blocking Kodi VFS cancellation
limits still apply. Parsing/merging can still briefly block readers.

## Validation

18 new native cases use the production updater thread and exact production DASH
request preparation, fetch/apply and merge method bodies, with real playlist
models. HTTP delivery and manifest parsing are controlled doubles; they do not
exercise actual XML parsing, providers or CDMs. Tests cover a stalled fetch,
nonblocking reader/try-lock entry, nested pauses, protected parsing, copied URL
parameters/validators, current-segment advancement during fetch, new periods,
failed/malformed responses, stop during fetch/parse/merge wait, synchronous DASH
updates and the unchanged legacy callback path.

All 18 pass natively and under ASan/UBSan (leak checking disabled in this traced
executor). The 90 active first-media, transport, anchor and record cases pass,
for 108 native cases total. AdaptiveTree.cpp, DASHTree.cpp, AdaptiveStream.cpp
and Session.cpp compile to native objects against actual Kodi/pinned ISA/Bento4
headers and pugixml 1.14 headers. The original merge body comparison, nine-patch
clean reconstruction, syntax and document-link checks pass. No ThreadSanitizer,
full addon linking, target Pi build or provider playback is claimed.

```sh
python3 tools/isa-startup/run-manifest-lock.py \
  --source /path/to/patched/ISA \
  --kodi-include /path/to/kodi/xbmc/addons/kodi-dev-kit/include \
  --bento-include /path/to/include-containing-bento4
```

Add `--sanitize` and, where tracing prevents leak checking,
`ASAN_OPTIONS=detect_leaks=0`. The runner needs C++17, pthreads, pkg-config/libcurl
and a complete patched source checkout. It extracts the exact DASH phase/merge
methods from that checkout and compiles the production updater/models.

## Build and target checks

Remove the retired experiment's exact filenames when staging manually:
`908-playback-initialization-plan.patch` from ISA and
`kodi-900.11-playback-init-plan.patch` from Kodi. Keep the new, differently named
`908-dash-manifest-lock.patch`. Clean/rebuild ISA, install
`inputstream.adaptive-21.5.26.15.zip` and restart Kodi. The already-installed
experimental Kodi image is compatible; ISA does not advertise its private bit.
Its unused code disappears on the next clean image rebuild without patch 900.11.

The clean revision-14 rollback is preserved separately for comparison:
[LibreELEC.tv](https://github.com/sierrahotel/LibreELEC.tv/commit/28f04bb0fe4089ff478460b09513b4b42b9f4db1)
and [staging](https://github.com/sierrahotel/LibreElec-dev/commit/97d29f3fca7a904260e658436c10932a6298e6b9).

With debug enabled, expect `Manifest update: fetching request snapshot outside
playlist lock`, `fetch complete; waiting for reader pauses`, then `parsing and
merging under playlist lock`. Reader init/segment work can appear during the
fetch interval. Compare repeated Channel 5/Channel 4 starts against .12/.14;
include quality/audio/subtitle changes, stop/restart, seek, live-window movement
and period/ad transitions. Confirm alignment and ongoing playback. Startup
benefit depends on an update overlapping reader work; no fixed saving or new
.15 target timing is claimed.
