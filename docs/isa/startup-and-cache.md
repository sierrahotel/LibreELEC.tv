# Startup repetition and the cache decision

## Decision

A new cache is **not required for correct playback**. After the source fix,
a small initialization-only cache remains a reasonable optional optimization.
The latnc4 target capture confirmed revision 21.5.26.7 removed seven redundant
video-init requests. Revision 21.5.26.8 addresses the separately observed DASH
startup alignment issue with a [shared anchor](live-start-anchor.md). No cache
or additional startup fetch concurrency has been implemented.

## Why the original repetition occurred

DASH parsing calls `AdaptiveTree::InsertPsshSet` for representations and stores
the returned record index on each representation. `CPeriod::InsertPSSHSet`
previously found matching records but appended a new record whenever the match
already had a positive usage count.

`InitializeDRM` subsequently processes those records. When the manifest lacks
the required initialization metadata, `ExtractStreamProtectionData` chooses a
representation from the record's adaptation set, creates a temporary `CStream`
and reads its container setup. Repeated records for the same adaptation set can
therefore download the same selected representation's init resource repeatedly.

Patch 903 reuses matching active records within the same adaptation-set object
and encryption mode. The existing comparison still distinguishes media type,
PSSH data, key identifier and IV. URL-based sessions remain separate. The global
metadata comparator is deliberately left unchanged because period-change logic
also uses it.

This removes redundant work before adding a byte cache. It does not pool CDM
sessions between clients or change the cryptographic implementation.

## What remains afterwards

The temporary probe stream is disabled and destroyed. The chosen playback
stream later opens with its own adaptive stream, buffers and container reader.
It can request the same initialization resource again. That second container
reader still needs initialization data; reusing downloaded bytes would avoid the
second network transfer without removing the reader's setup work.

Separate audio adaptations can also require their own initialization probes.
An alternate audio track is a distinct input, not an automatic cache hit merely
because its init response has the same size as the selected track's response.

| Channel 5 operation in latnc3 | Observed time | Expected effect of patch 903 |
| --- | ---: | --- |
| Seven extra temporary video-init fetches | 2.723 s | Targeted by source record reuse |
| Later selected-video init fetch | 0.393 s | Remains; candidate for init-byte reuse |
| Later selected-audio init fetch | 0.404 s | Remains; candidate for init-byte reuse |

The remaining selected-video/audio opportunity is roughly **0.8 seconds in this
capture**, subject to correct request matching and response reuse rules. It is
not an additional guaranteed saving on every channel. Channel 4/Kayo did not
show the same probe/reopen duplication in the supplied startup logs.

The logs establish repeated URLs and lengths, not byte-for-byte body identity.
They are also pre-fix captures. Predicted request-count and timing changes still
need a post-fix playback capture.

## Constraints for a later cache prototype

The useful scope is successfully completed, explicitly identified initialization
responses within one playback session and period. Prefer sharing immutable bytes
between probe and playback consumers over transferring a live probe stream:
`CStream` also owns worker synchronization, reader/parser state and enable state.

An implementation would need all of the following:

- A session/tree owner that outlives both the temporary probe and real stream;
  per-`CStream` storage cannot bridge their lifetimes.
- Request identity covering the actual init resource, full URL/query, byte range,
  effective headers/authentication context and route. Different representations
  or adaptation contexts must not be conflated just because their sizes match.
- Invalidation on period/session change and relevant initialization/request
  context changes. Respect applicable response reuse/cache restrictions.
- A hard entry/byte budget; no unbounded retention of init data as qualities change.
- Storage of completed response bytes before stream-specific processing, with no
  failed, partial or cancelled response admitted as a reusable entry.
- Normal downstream initialization processing for every consumer. Reuse of bytes
  does not substitute for license checks or platform playback capability checks.
- Synchronization for concurrent consumers and cancellation of an in-flight
  request without poisoning a valid completed entry or blocking other tracks.
- Accounting that reports actual transferred bytes to the network/broker path
  and excludes cache-hit latency from network-bandwidth estimates.

This is a design boundary, not a claim that such a facility already exists.
Whether the extra implementation is worthwhile depends on the measured residual
startup delay after patch 903.

## What to optimize next

Measure the source fix first. If the remaining repeated init GETs are material,
prototype bounded session-local init reuse. Investigate addon request preparation
and connection reuse as separate opportunities. Parallelize only independent
requests that remain; two concurrent startup fetches per playback session is the
initial design limit, not a global cap on existing ISA workers.
