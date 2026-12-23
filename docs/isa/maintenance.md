# Maintaining and diagnosing this ISA build

## Source and patch ownership

LibreELEC.tv remains the canonical build/deployment source for this trial. A
separate ISA development checkout is useful for editing and tests; it is not a
second independently maintained deployment branch.

| Order | Patch | Responsibility |
| --- | --- | --- |
| 900 | `900-broker-budget.patch` | Settings, lease client, broker-aware selection and cancellable local transport |
| 901 | `901-global-admission.patch` | Admission/discovery, minimum confirmation and revocation handling |
| 902 | `902-broker-routing.patch` | Managed per-playback media routing |
| 903 | `903-startup-initialization.patch` | Reuse matching initialization records at source |
| 904 | `904-isa-documentation.patch` | Source comments describing ownership, transport, selection and lifecycle |
| 905 | `905-dash-live-start-anchor.patch` | Shared presentation-time anchor for initial DASH live startup |
| 906 | `906-dash-initialization-reuse.patch` | Bounded playback-tree initialization-response reuse |
| 907 | `907-init-reuse-diagnostics.patch` | Specific retention rejection reasons and safe policy summaries in debug logs |

Patches live under
`packages/mediacenter/kodi-binary-addons/inputstream.adaptive/patches/21.5.26-Omega/`.
The recipe retains upstream 21.5.26 and sets package revision 10. Patch 904 changes
comments only; it introduces no additional behavior beyond the prepared revision-7
startup fix. Patch 905 adds the [live-start anchor](live-start-anchor.md).
Patch 906 adds [initialization-response reuse](initialization-reuse.md).
Patch 907 adds diagnostics for the first rule that prevents retention; it does
not change eligibility, retention limits, scheduling or broker behavior.

Some older patches are also staged from hls-broker helpers. The older preparation
script writes revision 6, so build this updated LibreELEC package directly for
the trial. Do not edit multiple patch copies independently. If a dedicated ISA
fork becomes canonical later, pin its immutable commit/checksum in LibreELEC and
remove the equivalent patches and obsolete staging copies together.

## Source map

Paths below are relative to the ISA source checkout.

| Path / main symbols | Start here for |
| --- | --- |
| `src/main.cpp`, `CInputStreamAdaptive` | Kodi open/close, stream selection callbacks, demux output and stream-change events |
| `src/Session.*`, `CSession` | Admission/startup ordering, period changes, metadata probes, sample selection and seeking |
| `src/Stream.*`, `CStream` | Track ownership and reader/download teardown ordering |
| `src/AdaptiveByteStream.*` | Bento4 reads/seeks delegated to adaptive buffers |
| `src/common/AdaptiveTree.*` | Normalized playlist model, live updates and shared timeline synchronization |
| `src/parser/{DASH,HLS,Smooth}Tree.*` | Manifest-specific parsing and segment discovery |
| `src/common/Period.*` | Protection-record identity, indices and usage counts |
| `src/common/AdaptationSet.*`, `Representation.*` | Track alternatives, codec/resolution/bitrate data and timelines |
| `src/common/InitSegmentCache.h` | Immutable response bodies, matching, policy, expiry, bounded storage and replay |
| `src/common/AdaptiveStream.*` | Init/media request construction, downloads, buffering and quality transitions |
| `src/common/Chooser*.cpp`, `ReprSelector.*` | Chooser modes, settings/property overrides and rendition scoring |
| `src/common/BrokerBandwidth.*` | Lease protocol, renewal, admission waits and releases |
| `src/utils/CurlUtils.*`, `LoopbackTransfer.*` | VFS versus cancellable local HTTP, response reads and connection context |
| `src/samplereader/` | Container-specific readers and asynchronous sample operations |
| `src/decrypters/` | Supported CDM/platform interfaces and playback protection integration |
| `src/CompKodiProps.*`, `CompSettings.*` | Provider ListItem inputs and addon settings |
| `src/SrvBroker.*`, `CompResources.h` | Internal service registry and shared resources; not the network HLS broker |
| `lib/` and build dependencies | Bundled/container/CDM interfaces used by the preceding components |

Patch 904 adds intent comments at the important boundaries in this map. It does
not annotate every line or duplicate the vendor libraries' own documentation.

## Build and validation

From a full configured LibreELEC checkout:

```sh
PROJECT=RPi DEVICE=RPi4 ARCH=aarch64 scripts/create_addon inputstream.adaptive
```

Install `inputstream.adaptive-21.5.26.10.zip` and restart Kodi. Local validation used
verified package/source subsets rather than a full Pi build tree; no target addon
binary was built in that validation environment.

The native regression runner and its 17 cases are documented in
[the stage-1 record](../../tools/isa-startup/README.md). These compile the actual
playlist code; they do not exercise a real CDM, the entire parser suite or Kodi
playback. Source annotations are additionally checked to preserve executable
tokens, and the ordered patches are checked on a clean source baseline.

Documentation validation on 23 December 2026: all 17 native cases passed after
annotation; GCC preprocessing comparison found no non-comment changes in the
19 annotated source/header files. All five patches applied cleanly and recreated
those files exactly, and seven relative document links were checked. No full
addon build or new playback timing was performed for the documentation change.

Revision 9 validation: all 83 initialization-reuse cases passed natively and
under AddressSanitizer/UndefinedBehaviorSanitizer (leak checking disabled in this
traced executor). The existing 19 anchor and 17 initialization-record cases also
passed. All seven ordered patches were checked against the clean source subset.
The cache tests compile the production cache/replay helper; they do not execute
Kodi VFS, the complete download pipeline or a real server/CDM. A full target
build and playback capture remain necessary.

Revision 10 validation: all 113 reuse/helper cases passed natively and with
AddressSanitizer/UndefinedBehaviorSanitizer (leak checking disabled). These
include 30 new diagnostic cases, reason-output checks in the existing cases,
summary classification and arbitrary-header/log-injection checks. All eight
patches apply cleanly and recreate the two changed source files exactly.
Package shell syntax, Python compilation and relative document links passed.
Full addon build and target diagnostic capture remain pending.

For a target test, compare Channel 4, Channel 5 and direct Kayo with the same
initial ISA settings. Capture addon invocation, manifest completion, license
completion, init requests, demux creation and renderer configuration. Then test
quality changes, stop/restart, period/ad transitions, audio/subtitle selection,
seek/pause where supported and simultaneous client starts. Observe CPU on each
host separately; thread count alone does not show CPU saturation.

## Reading logs

| Observation | Interpretation / next check |
| --- | --- |
| Same init URL opened repeatedly on one startup path | Count real HTTP opens/completions and temporary `AS-*` instances; compare period records |
| Repeated `GetCapabilities` or missing-KID messages | Not automatically a repeated license request or HTTP retry; correlate actual request timestamps |
| Addon HEAD then ISA GET | Distinct methods/purposes; inspect the addon's validation or redirect requirement |
| Low first rendition with a large broker ceiling | Compare startup estimate, video allowance, user/resolution bounds and later measured samples |
| Long regional setup but tiny broker pacing waits | Investigate connection setup, round trips, provider/API sequencing and relay behavior |
| Increasing `AS-*` identifiers after quality changes | Stream construction can be normal; count active work rather than cumulative IDs |
| Brief empty demux result | Distinguish waiting, stream-change and period transitions from terminal failure |
| Slow stop | Identify the blocking transport/reader and cancellation support before adding workers |

The existing debug output can include signed URLs, request headers or license
configuration. Redact credentials before sharing captures, while retaining host,
path identity, byte range, status and timestamps needed to compare requests.

## Updating this documentation

Keep the version/patch scope at the top of the guide accurate. When changing
transport, update the routing and cancellation descriptions; when changing
workers, update the ownership table; when changing initialization reuse, update
the record-versus-byte-cache distinction and its tests. Record observed timing
separately from predicted savings.
