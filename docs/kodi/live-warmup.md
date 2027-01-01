# 7+ and Channel 4 warmup integration

Branch `feature/isa-warmup-integration` extends the tested native prototype.
This fork contains all native build inputs; no files need transferring from
LibreElec-dev to build Kodi or IPTV Simple.

| Component | Change |
| --- | --- |
| Kodi 21.3 | 900.13 follows 900.12: additive IPTV instance/UID hints, independent warm lifetime, fresh preparation, warm preference, owner-scoped idle cancellation |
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

Automatic provider integration additionally requires Broker routing **0.2.1**
and the optional 7+/Channel 4 Python patches. Those are staged separately from
LibreElec-dev, matching the existing Python-addon workflow. The full
[installation, lifecycle and RPi acceptance guide](https://github.com/sierrahotel/LibreElec-dev/blob/feature/isa-warmup-integration/tools/live-warmup/README.md)
includes exact source hashes and a staging tool that leaves installed addons
untouched. Provider updates can overwrite local Python patches.

The addon master switch defaults off. Warmup availability is 60 seconds by
default, adjustable from 5 to 120 seconds. It is separate from Kodi's ordinary
30-second curl idle retention. Only supported live prediction entries are used;
no background licence request, media-body download or ISA/CDM session starts.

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
