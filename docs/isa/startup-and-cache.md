# Startup repetition and the cache decision

## Current decision: revision 11

Retain the source duplication fix and shared live-start anchor. Remove the
initialization-byte cache and its diagnostic patch introduced in revisions 9–10.
Proceed with [bounded original-request concurrency](startup-concurrency.md),
retained in revision 12 alongside [selected first-media priming](first-media-priming.md).
No broker behavior change is part of this update.

## The source fix remains valuable

DASH parsing records initialization metadata per representation. Before patch
903, matching active records could be duplicated, causing repeated temporary
probes of the same selected video representation. Patch 903 shares matching
records within the same adaptation object and mode while preserving the existing
metadata distinctions and reference counts. The latnc4 target capture confirmed
seven redundant Channel 5 video-init requests were removed.

Later playback readers still need their own container initialization. Selected
video and audio can therefore each fetch an init once for a temporary probe and
again for actual playback. This is different from the original duplicate-record
bug. The shared presentation-time anchor in patch 905 fixes the separately
observed DASH initial track alignment issue and remains unchanged.

## Why byte retention was rolled back

The revision-9/10 trial stored completed raw responses for up to ten seconds,
bounded by response freshness and conservative identity/policy checks. The
supplied Channel 5 logs showed no stores/hits. Revision-10 diagnostics established
that explicit public permission was absent and max-age was only one second.
Video reopened roughly 3.22 seconds after its probe completed; audio roughly
0.93 seconds later. The previously estimated 0.8-second duplicate-transfer saving
was not realized. Channel 4/Kayo had not shown equivalent duplication to remove.

The measured workload therefore did not justify that cache layer's complexity.
[The retired trial](initialization-reuse.md) remains documented in Git history.
The replacement uses two original requests with bounded staging and exactly one
consumer each. Cache policy is not relaxed, and a later playback GET still goes
to the normal transport.

## Validation focus

Compare the same channels/settings and measure addon invocation, manifest
completion, probe start/completion, normal license completion, demux creation and
OnAVStarted. Verify original probe HTTP operations overlap and do not duplicate
when their results are consumed. Quality changes, stop/restart, period changes,
audio/subtitle selection and multiple clients remain target regression cases.
