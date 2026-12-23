# Architecture and ownership

## Core objects

| Object | Responsibility and lifetime |
| --- | --- |
| `CInputStreamAdaptive` | Kodi-facing callbacks in `main.cpp`; holds a shared playback-session reference |
| `CSession` | Coordinates the chooser, manifest tree, exposed streams and CDM sessions for playback |
| `AdaptiveTree` and parser subclasses | Own periods, adaptation sets, representations and timelines; may update a live manifest |
| `IRepresentationChooser` | Selects a representation using settings/properties and, for the default chooser, the project broker allocation |
| `CStream` | Owns an `AdaptiveStream`, byte-stream adapter, container file and sample reader |
| `AdaptiveStream` | Downloads and buffers segments for one stream; borrows playlist objects from the tree |
| `CAdaptiveByteStream` | Adapts buffered stream reads/seeks to Bento4's byte-stream interface |
| `ISampleReader` subclasses | Parse samples from MP4, MPEG-TS, ADTS, WebM or subtitle inputs |
| `CSrvBroker` | Internal access to settings, ListItem properties and shared resources such as cookies |

The usual automatic mode exposes a selected representation for each adaptation
set. Manual selection can expose multiple representations. Short-lived metadata
probes also use `CStream`, so an `AS-*` object in a log is not necessarily a
separate visible track, client or player.

## Opening and reading

1. `CInputStreamAdaptive::Open` passes the manifest URL and Kodi properties into
   the service components and creates a session.
2. `CSession::Initialize` configures admission, downloads and parses the manifest,
   and confirms the minimum video requirement when broker participation is active.
3. `InitializePeriod` prepares applicable CDM state and builds stream descriptions.
   Missing initialization metadata can cause temporary stream probes at this stage.
4. Kodi queries stream information and calls `OpenStream` for selected tracks.
   ISA starts their adaptive streams and creates suitable container readers.
5. `DemuxRead` calls the session to select a ready reader and returns a sample.
   While a reader is working, ISA can return a temporary empty packet. A quality
   change can instead produce `DEMUX_SPECIALID_STREAMCHANGE` and a stream reopen.
6. Seeking, live updates and period changes alter timelines/reader state through
   their existing synchronization. A new period can reuse compatible protection
   metadata; this does not imply reuse of the old period's HTTP response bodies.

`Open` success, demuxer creation, the first renderer configuration and the first
visible picture are different milestones. Startup analysis should identify the
same milestone consistently across channels.

## Buffer and cache boundaries

Initial DASH live starts use a shared [presentation-time anchor](live-start-anchor.md)
to select track intervals. The anchor is period-owned metadata, separate from
downloaded initialization bytes and segment buffers.

| Mechanism | What it retains | Scope |
| --- | --- | --- |
| Adaptive stream segment buffers | Bytes being downloaded/read for a stream | One `AdaptiveStream` |
| `CAdaptiveByteStream` | Access to its adaptive stream | One adapter; no independent shared body cache |
| `AP4_File` and sample reader | Parsed container/track/sample state | One `CStream` |
| `StartupWindow<CStream>` / `StartupDownload` | Original response bytes awaiting one probe consumer | At most two jobs per initialization pass; 256 KiB queued per job, with backpressure |
| Period protection records | Metadata and representation reference counts | One period |
| Internal cookie resources | Cookie state when that configuration is enabled | ISA resource component |
| Kodi/libcurl connection reuse | Transport/session state | Transport-dependent |
| `LoopbackTransfer` buffer | Response bytes for one local-relay request | One transfer |

Connection reuse avoids connection setup; it does not eliminate a subsequent
GET. The inspected `CUrl::Open` VFS path uses `ADDON_READ_NO_CACHE`. Revision
11 removes the revision-9/10 initialization-body cache. The replacement
[startup window](startup-concurrency.md) overlaps independent original requests;
it never satisfies a later request from a previous response.

`AdaptiveStream::DownloadImpl` can fill a caller vector or pass bytes through
`AdaptiveTree::OnDataArrived` into segment storage. Original startup responses
use that same processing and notifications. The temporary probe and later
playback reader retain separate downloads and parser state. Revision 12 adds
[first-media priming](first-media-priming.md): enabled, ready DASH A/V readers
queue their first media segment before any reader waits for data. This uses
existing stream workers and buffer slots, preserves initialization bytes and
read positions, and leaves the normal transition/timestamp logic in control.

## Execution contexts

| Context | Creation/behavior | Maintenance consequence |
| --- | --- | --- |
| Kodi callbacks | Supplied by Kodi | Do not assume every callback has exclusive session access |
| Startup HTTP job | Created for an eligible original DASH metadata-probe request | At most two in the window; parsing/CDM stays on the session thread; joined when the probe is released |
| Adaptive stream worker | Created when an adaptive stream starts | Per stream, including temporary probes; more than one can exist |
| Sample-reader async operation | `std::async(std::launch::async, ...)` | Separate from HTTP worker; owner waits before resetting its state |
| Manifest updater | Tree worker when periodic updates apply | Protect timeline mutations and stop it before destroying parser state |
| Broker renewal | One worker for a configured default-chooser broker client | One-second control polling; not media downloading |
| Broker release queue | Lazily created addon-wide worker | Best-effort releases; joined at addon unload |
| Local-relay transport | libcurl multi polling in the calling context | Adds no worker thread itself |

This table is an ownership map, not a fixed OS thread-count promise. Kodi,
platform libraries and the CDM can add their own execution contexts. Limiting a
startup fetch window to two jobs does not impose a two-thread limit on ISA.

In this deployment, ISA runs on the Raspberry Pi 4 clients; the Intel i3 broker
and the Pi 3B+ SOCKS host have independent scheduling and resource limits.

## Shutdown

`Close` removes the inputstream's published session reference and signals
`RequestStop`. Existing shared owners can keep the session alive while work
finishes. Cancellation support varies by transport; a signal is not a guarantee
that every blocking operation has already returned.

`CStream::Disable` stops downloading, waits for any asynchronous sample read,
disposes worker data and resets the reader/container/byte-stream components.
Preserve this ordering. The tree's update worker must also stop before its
parser-specific objects are destroyed. Release requests are queued so their
network round trip is separate from the main session teardown path; lease
expiry remains the fallback if a release is dropped or fails.

## Libraries and decoding

Bento4 supplies MP4/container parsing and byte-stream interfaces. The bundled
MPEG-TS and WebM code supports those reader paths. CDM/platform interfaces handle
supported protected playback. These are dependencies of the architecture even
though this project's annotations focus on ISA-owned coordination code.

ISA normally returns demuxed samples to Kodi's decoding pipeline. The optional
`CVideoCodecAdaptive` path delegates supported video operations through the CDM
interface. Do not infer that every ISA stream is software-decoded inside ISA.

Revision 15 separates periodic DASH update HTTP from protected reader state.
The updater snapshots under its mutex, fetches without it, then waits for reader
pauses before parsing and applying the original merge. See [manifest locking](manifest-lock.md).
