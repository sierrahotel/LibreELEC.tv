# Broker control, selection and routing

## Three separate responsibilities

| Responsibility | ISA/project component | Deployment endpoint |
| --- | --- | --- |
| Admission and rendition allowance | `BrokerBandwidth` through the default chooser | Broker control URL, normally port 8099 |
| Direct upstream HTTP forwarding | Managed Kodi/addon HTTP route | Forward listener 8100 |
| Regional upstream HTTP forwarding | Managed Kodi/addon HTTP route, then SOCKS5h | Forward listener 8101; upstream SOCKS service 1080 |

The control URL is not the media proxy setting. Lease requests use direct
libcurl with proxy bypass. Media follows Kodi's managed route, or a local addon
relay whose upstream requests are routed by the addon integration. The broker's
native HLS/TS ingestion workers do not process these ISA samples.

For this deployment, the Intel machine hosts the broker, Kodi runs on Pi 4s,
and the Pi 3B+ at `10.55.4.130:1080` hosts the regional SOCKS service. ISA itself
does not configure 3proxy's connection concurrency.

## Configuration surface

| Input | Meaning |
| --- | --- |
| ISA chooser: Adaptive/default | Implements the broker-aware chooser in this patch series |
| Bandwidth broker URL | Control-service origin, including scheme and optional port |
| Bandwidth broker token | Control credential; do not publish it in examples/log captures |
| Bandwidth broker manifest URL prefix | Restricts participation to matching playback URLs; empty matches all |
| `inputstream.adaptive.broker_route` | Per-playback managed media route |
| Manifest/stream headers and parameters | Provider HTTP context; unrelated to the broker control token |
| Chooser/resolution/bandwidth properties | Provider overrides and user settings used in representation selection |

The default chooser creates `BrokerBandwidth` only when URL and token are set
and the manifest matches the prefix. Other chooser types should not be assumed
to participate merely because the settings are populated. Broker participation
and successful media routing need to be verified separately.

## Admission sequence

Before the mandatory manifest fetch, ISA requests a lease. Startup can proceed
with full admission or a bounded discovery grant. After parsing, the chooser
reports the lowest video representation it found and confirms full admission
before period initialization continues. Discovery permits learning the minimum;
it is not permission to stream indefinitely.

The protocol-3 client sends `POST /isa/v1/lease` with:

- `X-Broker-Control`: configured credential.
- `X-Broker-Session`: generated playback-session identifier.
- `X-Broker-Protocol: 3`.
- `X-Broker-Video-Bps`: last selected video bitrate.
- `X-Broker-Lowest-Video-Bps`: discovered minimum video bitrate.

The reply contains a state and limit: `waiting`, `discover`, `admitted`,
`rejected` or `revoked`. The client also accepts its legacy numeric reply format.
The reply parser validates the state/limit combination rather than treating any
HTTP 200 as permission to play.

`WaitUntilAdmitted` normally has a five-second deadline. Renewal currently polls
once per second. More than six seconds without a valid renewal reply causes
revocation; request timing means this is not an exact wall-clock cutoff. Explicit
rejection/revocation also stops playback. A deliberate user stop suppresses a
misleading capacity notification. Destruction queues `POST /isa/v1/release`.

These intervals describe the inspected client. Broker-side expiry and capacity
policy are separate and should be checked in the broker code/configuration.

## Selection allowance versus download speed

The chooser uses its measured/startup estimate and configured bandwidth bounds,
clamps the available figure to the broker ceiling, and reserves 90% for a video
representation. It does not substitute the full allocation for a low initial
estimate. Resolution, codec and applicable playback capabilities also constrain
which representation is selected.

The supplied captures show a 2 Mbps initial estimate and 12 Mbps broker ceiling.
The initial video allowance is therefore about 1.8 Mbps, rather than 10.8 Mbps.
As media measurements change, the chooser can select higher renditions.

All these figures are **bits per second**. Download logs can report **bytes per
second**; multiply by eight before comparing them. The rendition ceiling is not
a per-request socket speed cap. Short transfers can burst under the broker's
separate aggregate transport scheduler; this deployment has a 40 Mbps pool.

Tiny initialization files are poor measurements of connection throughput.
`DownloadImpl` generally excludes small responses from bandwidth estimation,
with a project exception for actual managed video media segments. Any future
cache hit must also avoid becoming a fictitious network-speed measurement.

## HTTP transport paths

`CUrl` normally uses Kodi VFS and passes the managed `broker-routing` option to
Kodi. Eligible local HTTP relay GETs with cancellation support and internal
cookies disabled can instead use `LoopbackTransfer`. That path bypasses proxies
for its local hop, polls libcurl on the caller's thread and leaves the relay's
upstream requests to the relay integration. A relay redirect can fall back to
Kodi's handling.

Cookies, headers, local relay behavior and route selection therefore belong in
any connection-reuse or initialization-cache investigation. An ISA lease alone
does not prove that a particular CDN connection traversed listener 8100/8101.

The current broker identifies the transport client using its peer IP. The ISA
session identifier manages lease lifetime; it does not give NAT-sharing clients
independent transport identities.
