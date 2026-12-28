# InputStream Adaptive developer guide

This guide documents upstream ISA **21.5.26-Omega** at commit
`23408503aa0330e5b731977f451bbacf32992e4f`, with this project's LibreELEC
broker patches and the project startup fixes for package **21.5.26.19**. It describes
the inspected code, not every ISA release. The startup fix has native regression
coverage; target playback validation is still pending.

ISA is Kodi's adaptive-streaming input addon. A video addon supplies a manifest
URL and playback properties. ISA parses the manifest, selects representations,
downloads their segments and exposes tracks and media samples through Kodi's
inputstream interface. Kodi normally owns decoding, presentation and audio/video
output; ISA also provides an optional video-codec integration for supported CDM
paths. ISA does not provide the provider login or channel catalogue itself.

## Read next

| Guide | Questions answered |
| --- | --- |
| [Architecture](architecture.md) | Object ownership, data flow, buffers, workers and teardown |
| [Broker integration](broker-integration.md) | Admission, bitrate selection, routing and ports |
| [Startup and cache decision](startup-and-cache.md) | Source duplication fix, cache rollback and the next startup optimization |
| [Startup concurrency](startup-concurrency.md) | Two-request metadata-probe window, original-response delivery, cancellation and testing |
| [First media priming](first-media-priming.md) | Start selected A/V media together using existing workers, without consuming init data |
| [Retired byte-cache trial](initialization-reuse.md) | Why revisions 9–10 were removed |
| [Live-start anchor](live-start-anchor.md) | Shared initial DASH track selection and rounding regression coverage |
| [Maintenance](maintenance.md) | Source map, patch ownership, building, tests and diagnosis |
| [Startup failure handoff](startup-failure-handoff.md) | Opt-in caller correlation, deferred notification and bounded addon recovery |
| [CDM key failures](cdm-key-failures.md) | Persistent HTTP-200/unusable-video-key notification, grace period and recovery |
| [Local licence HTTP trace](license-http-trace.md) | Separate sensitive opt-in request/response files, limitations, sanitization and target checks |
| [Licence failures](license-failures.md) | Safe opt-in HTTP rejection diagnostics, initial failure propagation and target validation |

## Inputs and outputs

| Interface | Input | Output |
| --- | --- | --- |
| Video addon / Kodi | Manifest URL and `inputstream.adaptive.*` properties | Session open success/failure and stream descriptions |
| Manifest parser | DASH MPD, HLS playlist or SmoothStreaming manifest | Periods, adaptation sets, representations and segment timelines |
| Track transport | Segment URL, query parameters, request headers and optional byte range | Response status/headers and bytes in a stream buffer |
| Sample reader | Container bytes and track context | Codec information, timestamps, sample data and applicable crypto metadata |
| Kodi demux API | Read, seek, enable/disable and stream-open callbacks | Samples, temporary empty packets, stream-change notifications or termination |
| External broker client | Endpoint/token settings and selected/minimum video bitrate | Admission state and rendition-selection allowance |

The content-provider's supported DRM/CDM workflow remains responsible for license
acquisition and authorized playback. Initialization metadata and CDM state are
different objects from downloaded response bodies.

## Relationships

```mermaid
flowchart TD
    K["Kodi and video addon"] --> I["ISA inputstream API"]
    I --> S["Playback session"]
    S --> M["Manifest tree and chooser"]
    S --> T["Track streams and sample readers"]
    M --> T
    M -->|"Lease control"| B["HLS broker: 8099"]
    T -->|"Samples and stream information"| I
    T -->|"HTTP fetches"| R["Kodi HTTP route or addon relay"]
```

The external broker branch is enabled only by the project-specific configuration.
The diagram summarizes responsibilities; a local addon relay may perform its own
upstream HTTP requests, and container/DRM details vary by stream.

## Terms

| Term | Meaning here |
| --- | --- |
| Period | A presentation interval/chapter with its own track and initialization context |
| Adaptation set | A group of alternatives for a logical track, such as video or an audio language |
| Representation | One alternative, usually a particular bitrate, resolution or codec |
| Initialization segment | Container setup data needed before reading media fragments |
| PSSH / key identifier | Public protection metadata used to configure the supported CDM workflow |
| Protection record | ISA's period-local metadata entry referenced by representations; not a downloaded file |
| Sample | A demuxed media unit with timing and codec context |
| `CSrvBroker` | ISA's internal singleton for settings, properties and resources |
| `BrokerBandwidth` | This project's network client for the external HLS bandwidth broker |

## Source authority

The canonical build input is
`packages/mediacenter/kodi-binary-addons/inputstream.adaptive/` in LibreELEC.tv.
Upstream source is available at the
[pinned ISA commit](https://github.com/xbmc/inputstream.adaptive/tree/23408503aa0330e5b731977f451bbacf32992e4f).
Project behavior is added by the ordered patches described in
[maintenance](maintenance.md). The source annotations are delivered as a separate
comment-only patch, so they reach the source actually compiled by LibreELEC.

Revision 14 restores .12 behavior with a monotonically increasing package
version. The [retired .13 experiment](playback-initialization.md) remains in Git
and is excluded from the active build. No coordinated Kodi change is required.

Revision 15 adds [periodic DASH manifest fetch isolation](manifest-lock.md) on
the restored baseline; the coordinated .13 experiment remains inactive.
