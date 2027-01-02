# 7+ and Channel 4 warmup integration

Branch `feature/isa-warmup-integration` extends the tested native prototype.
This fork contains all native build inputs; no files need transferring from
LibreElec-dev to build Kodi or IPTV Simple.

| Component | Change |
| --- | --- |
| Kodi 21.3 | 900.12–900.14: IPTV hints, owner-scoped connection preparation/cancellation, early manifest/licence origins and Python open-status binding |
| IPTV Simple 21.11.0, revision 4 | Read-only private channel catalogue on GetChannels; playback/catch-up lookup remains unchanged |
| ISA | No new patch for this phase |

Cross-build on the x86 host as usual:

```sh
PROJECT=RPi DEVICE=RPi4 ARCH=aarch64 make image
PROJECT=RPi DEVICE=RPi4 ARCH=aarch64 scripts/create_addon pvr.iptvsimple
```

Use the normal clean/rebuild procedure for existing build trees. Install both
the new Kodi binary/image and PVR addon zip on the RPi. No compiler is needed
there. Keep the existing native warmup opt-in and ISA broker credentials.

Automatic provider integration additionally requires Broker routing **0.3.0**
and the optional 7+/Channel 4 **+broker.2** packages or Python patches. These are supplied separately from
LibreElec-dev, matching the existing Python-addon workflow. The full
[installation, lifecycle and RPi acceptance guide](https://github.com/sierrahotel/LibreElec-dev/blob/feature/isa-warmup-integration/tools/live-warmup/README.md)
includes exact source hashes and a staging tool that leaves installed addons
untouched. Provider updates can overwrite local Python patches.

The addon master switch defaults off. Warmup availability is 60 seconds by
default, adjustable from 5 to 120 seconds. It is separate from Kodi's ordinary
30-second curl idle retention. Only supported live prediction entries are used;
no background licence POST, media-body download or ISA/CDM session starts.

Metadata freshness remains capped at 60 seconds or earlier provider expiry,
even with 120-second connection availability. Native cancellation now only
looks up existing idle pairs; an absent target cannot grow the curl pool.
Broker routing 0.2.1 also isolates prepared metadata per job, claims each job
once, and cleans up idle warmth if result publication fails.

Host checks compile the changed native source files and exercise real libcurl
against the production broker with verified local TLS. The actual catalogue
writer and pool-selection method have focused compiled tests in LibreElec-dev.
The navigation policy regression passes; the workspace denies AF_UNIX socket
creation, so its live socket round-trip needs the RPi. Full image linking and
7+/Channel 4 playback are also device/build-host acceptance steps.

## Early two-channel origin extension

Kodi patch 900.14 follows 900.13. It supports a credential-free HTTPS root HEAD
that can retain a reusable connection after 404/405, canonicalizes default HTTPS
ports and exposes the actual Python VFS open result through File.isOpen().
Rebuild Kodi including generated Python bindings; the earlier experimental
binary does not expose this API. There is no additional ISA/IPTV Simple patch.

Install Broker routing 0.3.0 and the complete provider +broker.2 packages with
the expanded broker budget. Both source patches and ZIPs are kept in
LibreElec-dev. Up to four known origins cover two predicted channels; duplicate
origins share a connection. Licence POSTs, CDM creation and media downloads
remain foreground operations. Per-origin partial success and cleanup are
reported explicitly. See LibreElec-dev tools/live-warmup/ORIGINS.md.

## Probe diagnostics

Kodi patch 900.15 adds debug-level `[broker-warmup-native]` records for probe
HTTP/curl results and timings, server close/keep-alive hints, control outcomes,
borrow age and changed-socket fallback. Rebuild Kodi with this patch; existing
routing 0.3.0 and provider +broker.2 ZIPs remain valid. No probe target, timeout,
budget or playback policy changes. See LibreElec-dev tools/live-warmup/ORIGINS.md
for fields, interpretation and privacy boundaries.

## Selected manifests and liveness

Kodi 900.16 adds broker ticket liveness and proof of ordinary replacement
connections before foreground HTTP. Deploy the matching broker, routing 0.4.0
and provider +broker.3 ZIPs. Servers retain their own idle policies; no fixed
licence timeout or background refresh loop is assumed. The matched guide is
LibreElec-dev tools/live-warmup/LIVENESS.md. Rebuild Kodi; keep existing ISA and
IPTV Simple packages.
