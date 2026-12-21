# Kodi managed routing

The client patches target Kodi 21.3-Omega, InputStream Adaptive 21.5.26-Omega
with the broker bandwidth patches, and SlyGuy Common 0.87.9. They use the
existing broker v4 listeners. The ISA lease and renewal traffic still uses the
configured broker lease endpoint on 8099.

## Build

This LibreELEC branch already carries the Kodi routing patch and the ordered
ISA patches in their package directories. Build LibreELEC and ISA from this
branch together. Apply [the SlyGuy Common patch](slyguy/managed-routing-0.87.9.patch)
at the root of the unpacked `script.module.slyguy` 0.87.9 add-on when using
SlyGuy playback, then install the patched Common package. Recheck the patch
after updating Common.

From `tools/broker-routing`, package the settings add-on with
`python3 -m zipfile -c script.broker.routing-0.1.1.zip script.broker.routing`.
Install it using Kodi's **Install from zip file** and open **Broker routing**
under program add-ons.

## Configure

| Choice | Outbound route |
| --- | --- |
| Inherit | The parent selection, then listener 1 if enabled, then Direct |
| Direct | Kodi's native route with proxies disabled for managed traffic |
| Broker listener 1 | The broker's direct HTTP forward listener, normally 8100 |
| Broker listener 2 | The broker's regional HTTP forward listener, normally 8101 |

Configure the host and port for each listener you enable. Assign individual
add-ons or CUTVAM providers through **Broker routing**, then enable managed
routing. A disabled listener is skipped when resolving a rule. An enabled
listener that fails produces a connection error. Changes apply to new
invocations. Restart playback to use a new route.

For CUTVAM, the add-on lists provider and menu-entry choices from the installed
menu declarations. The route for a declared entry has precedence over its
provider default, then the CUTVAM default. CodeQuick supplies decoded entry
IDs at dispatch. Playback resolved through the patched SlyGuy relay retains
the route of the originating add-on.

## Coverage

Managed routing covers the Kodi video plug-in invocation paths through
Requests, urllib and the patched HTTP VFS calls, plus the playback paths in
Kodi and ISA. ISA preserves the existing single active playback model. Custom
native clients, raw sockets and other inputstream add-ons need their own
transport integration. Native FFmpeg playback also honours libavformat's
`no_proxy` environment setting. Unclassified traffic arriving at either broker
listener follows that listener. Kodi background traffic outside managed video
plug-in invocations follows its normal settings.

The integration needs on-device verification on the paired Kodi and ISA
build. Exercise BBC iPlayer, CUTVAM Channel 4, Channel 5 and UKTV Play, and
SlyGuy. Check initial API calls, manifests, media, redirects, licence renewal,
the existing lease endpoint and a disabled-listener case.
