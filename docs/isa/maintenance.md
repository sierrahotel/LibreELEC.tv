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
| 906 | `906-dash-startup-downloads.patch` | Two original HTTP requests for independent DASH metadata probes, with bounded staging |
| 907 | `907-first-media-priming.patch` | Prime selected playback A/V media before reader waits, using existing workers |
| 908 | `908-dash-manifest-lock.patch` | Snapshot/fetch/apply periodic DASH updates without blocking readers during HTTP |
| 909 | `909-license-failure-reporting.patch` | Safe optional diagnostics and early rejection of a failed initial licence HTTP exchange |

Patches live under
`packages/mediacenter/kodi-binary-addons/inputstream.adaptive/patches/21.5.26-Omega/`.
The recipe retains upstream 21.5.26 and sets package revision 16. Patch 904 changes
comments only; it introduces no additional behavior beyond the prepared revision-7
startup fix. Patch 905 adds the [live-start anchor](live-start-anchor.md).
Patch 906 now adds [startup concurrency](startup-concurrency.md). The former
`906-dash-initialization-reuse.patch` and `907-init-reuse-diagnostics.patch` are
retired and removed. Their byte-cache implementation and tests are not build
inputs in revision 12. Current patch 907 adds [first-media priming](first-media-priming.md);
it is a different file from the retired diagnostic patch. Patches 903 and 905
remain unchanged.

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
| `src/common/StartupDownload.h` | Two-slot ownership window, bounded original-response pipe, single consumption and cancellation |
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

Install `inputstream.adaptive-21.5.26.15.zip` and restart Kodi. Local validation used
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

Revision 11 validation: all 33 startup window/pipe/transport cases passed
natively and under AddressSanitizer/UndefinedBehaviorSanitizer (leak checking
disabled). The 19 live-anchor and 17 record-reuse cases passed. The new tests
include a real local HTTP barrier proving two requests overlap and origin counts
proving one fetch per consumer, plus stalled-body cancellation. Session.cpp,
AdaptiveStream.cpp, CurlUtils.cpp and LoopbackTransfer.cpp compile to native
objects with the actual Kodi SDK and pinned ISA/Bento4 headers. These checks are
not a complete link, provider/CDM playback test or Raspberry Pi build.

Revision 11’s seven patches applied cleanly and reproduced its tested changed source.
Package shell/Python syntax and relative links were checked. Remove the retired
cache patches from any manually staged package directory and use a clean ISA
source rebuild, so a previously applied cache patch cannot remain in a build
work directory. Target addon build and startup timing verification remain pending.

Revision 12 validation: all 21 first-media cases passed against production
AdaptiveStream worker, buffer and timeline code with controlled HTTP delivery
and unrelated service doubles. These also passed ASan/UBSan with leak checking
disabled. The existing 33 startup-transport, 19 anchor and 17 record cases passed
(90 native cases total). Session.cpp, AdaptiveStream.cpp and AdaptiveTree.cpp
compile to native objects with actual pinned headers and the Kodi SDK. All eight
patches reconstruct the changed source exactly. This is not full addon linking,
Pi execution, or CDM/provider validation; those remain target checks.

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

## Revision 14: restore revision 12 behavior

The eight active patches remain 900–907 and reproduce .12 source exactly.
Remove `908-playback-initialization-plan.patch` from the ISA package and
`kodi-900.11-playback-init-plan.patch` from Kodi when staging manually, then clean
affected packages so old applied patches cannot remain in build directories.
The .13 experiment/protocol/tests are not active inputs. The historical record
and immutable commits are linked in [the retired experiment](playback-initialization.md).

ISA .14 can be installed on the already-built experimental Kodi image: it no
longer advertises the planning capability, so that image sends no private hints.
Removing the Kodi patch from the next image rebuild removes the unused code.

Revision 15 adds the independent DASH manifest-lock change, bringing the active
stack to nine patches (900–908). Its new 908 filename differs from the retired
.13 patch. See [scope, tests and target validation](manifest-lock.md).

Revision 16 adds patch 909, bringing the stack to ten patches (900–909). It
preserves .15 transport/concurrency and changes no provider selection, licence
request headers/payloads, broker policy or thread counts. See
[licence failure diagnostics and target checks](license-failures.md).

Revision 17 adds patch 910 (eleven active patches, 900–910): a separate,
explicitly enabled local licence HTTP trace. It does not alter request templates,
profiles, retries, workers or the broker. See [capture, limits and sanitization](license-http-trace.md).

Revision 18 adds patch 911 (twelve active patches, 900–911). It reports persistent
output-restricted/internal-error keys during actual CDM video decoding, with a
two-second recovery grace and one notification per decrypter. See
[CDM error notification scope and target checks](cdm-key-failures.md).

Revision 19 adds patch 912 (thirteen active patches, 900–912). A caller can opt
into a correlated, startup-only failure status channel and defer ISA's own
notification while it prepares recovery. No provider selection is added to ISA.
See [startup failure handoff](startup-failure-handoff.md).
