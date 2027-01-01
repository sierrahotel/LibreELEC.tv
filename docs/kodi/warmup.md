# Native connection warmup prototype

Branch `feature/isa-warmup-prototype`, based on this fork's integrated Omega
branch `feature/v4-kodi-routing` at `2e3478f8b7541c956cd42cb142145653976f4735`.
Paired broker branch: `sierrahotel/hls-broker:feature/isa-warmup-prototype`.

The native patch is already installed at
`packages/mediacenter/kodi/patches/kodi-900.12-broker-warmup.patch`; LibreELEC
applies it after `kodi-900.10-broker-routing.patch` while preparing Kodi 21.3.
No files need to be copied from LibreElec-dev. No client is installed or
reconfigured by publishing this branch.

## Scope

The new patch connects preparation to Kodi's real `CCurlFile` and retained
easy/multi pool. It sends a bounded HTTPS HEAD, keeps that connection in its
existing pool, and promotes the actual socket before a subsequent ordinary open
sends HTTP. There is no provider completion hook or speculative ISA/CDM player.
The existing routing option still determines the network path. Pools used by
this opt-in path are partitioned by proxy route and destination port as well as
the existing protocol/hostname keys. Duplicated handles cannot inherit a ticket.

The broker uses existing port 8099, client CIDRs, ISA control credential,
CONNECT/SOCKS transports, four-group admission and the shared byte clock.
Warmup has no playback reservation or MSG; its capped background byte queue
loses to all queued foreground traffic. Two warm relay claims at most can use
spare buffers/sockets; a real tune can reclaim them. A pending promoted tune
cannot be preempted as background.

Promotion is bound to peer, destination, listener, ticket, attempt and actual
local TCP source port. The five-second promotion deadline does not extend on
retries. Once the first foreground HTTP response completes successfully, the
ticket is retired and the tunnel uses ordinary client accounting. ISA retains
its existing single lease per client and normal release/expiry lifecycle. HTTP
completion certifies the transport handoff, not licence acquisition, decoded
frames or successful viewing; those remain ISA/player responsibilities.

Cancellation, incomplete HTTP, timeout, expired/stale ownership and ambiguous
acknowledgements close the uncertain connection. Before any HTTP is sent, a
failed socket/prerequisite check permits one normal cold open using fresh easy
AND multi handles. A completed redirect from an ordinary bodyless GET may also
retry cold to restore normal redirect handling. Partial requests/responses and
POST redirects are not automatically replayed by this helper.

## Opt-in test setup

On the broker, rebuild this branch and explicitly set:

```ini
FORWARD_PROXY_ENABLED=1
BROKER_WARMUP_ENABLED=1
# Keep the existing ISA_BUDGET_TOKEN / ISA_BUDGET_TOKENS and BROKER_CLIENT_CIDRS.
```

Kodi uses the enabled ISA addon's existing `adaptivestream.broker.endpoint` and
`adaptivestream.broker.token` settings. Credentials never appear in VFS options.
Add to Kodi's advancedsettings.xml and restart the test client:

```xml
<advancedsettings>
  <network>
    <brokerwarmup>true</brokerwarmup>
    <curlidletimeout>30</curlidletimeout>
  </network>
</advancedsettings>
```

`brokerwarmup` defaults false. `curlidletimeout` defaults to the existing 30
seconds and accepts 0–120 seconds; expiry is enforced on Kodi's existing idle
pool cleanup pass. It controls the shared Kodi curl pool, not an independent
ISA session grace timer. `curlkeepaliveinterval` remains TCP keepalive.

An explicit prototype call, on a worker thread, looks like:

```python
from urllib.parse import urlencode
import xbmcvfs

options = urlencode({
    'broker-routing': 'http://BROKER:8101',
    'broker-warmup': 'regional',
    'seekable': '0',
})
prepared = xbmcvfs.File(manifest_url + '|' + options)
prepared.close()
# Ordinary foreground opens use the existing broker-routing option only.
```

For listener 8100 use the corresponding proxy URL and `broker-warmup=direct`.
Preserve required origin headers when constructing the URL; merge options if
the URL already has a Kodi option suffix. Do not read the HEAD as media. Close
the File object promptly so another open can borrow its prepared pool entry.
The broker rejects a route claim that disagrees with the actual listener.
The opt-in option and proxy ticket header are not forwarded to origins.

This manual call is the prototype seam for the subsequent provider preparation
hook/coordinator. Automatic recently-played candidate selection, provider
resolution/result caching and provider-specific hooks are not implemented yet.
Those should follow an RPi/LibreELEC test of this native transport boundary.

## Verification

From this LibreELEC.tv checkout:

```sh
python3 tools/warmup-prototype/run.py --broker-root ../hls-broker
```

The runner compiles the original transport proof, then extracts the exact
`BrokerWarmup.cpp/.h` from the patch and compiles that helper into a second
native client. `--kodi-source PATH` additionally verifies an applied source
tree matches the helper in the patch. `--sanitize` enables ASan/UBSan;
`ASAN_OPTIONS=detect_leaks=0` is necessary under this executor's ptrace and
explicitly excludes leak scanning.

Tests cover verified local TLS on direct and SOCKS5h routes; one HEAD and one
GET over the same connection; separated, exact shared accounting; foreground
priority; bounded/preemptible resources; cancellation before/after promotion;
process loss; timeout, HTTP error and partial body; lost promotion/completion
acknowledgements; cold fallback; and ordinary reuse after ticket retirement.

Host component tests use libcurl 8.14.1 and HTTP/1.1. CurlFile.cpp,
DllLibCurl.cpp, AdvancedSettings.cpp and the helper have been compiled as native
objects against Kodi 21.3 headers. Patch application is checked against the
current native patch order. A complete LibreELEC/RPi image build, target curl
8.6.0 runtime test, actual Kodi playback, providers and latency measurements
remain unverified. Warmed HTTP/2 multiplexing is intentionally excluded.

## Build and provenance

This branch carries the warmup patch and host runner from LibreElec-dev commit
`8d3c42480c5c5fa2592f2c4344135c017ef32d2c`. The patch and C++ test clients are
byte-for-byte copies. Only the runner's patch location is adapted. The existing
20 corresponding native patches/ISA recipe match that development commit;
`native-patches.json` records the 21 mapped inputs, including the new patch.
ISA remains 21.5.26-Omega revision 19; pvr.hts and RapidJSON need no change for
this transport prototype. External Python provider addons remain separate.

For an existing build tree, clean Kodi before rebuilding so an already unpacked
source directory cannot hide a new patch. From the LibreELEC source root:

```sh
PROJECT=RPi DEVICE=RPi4 ARCH=aarch64 scripts/clean kodi
PROJECT=RPi DEVICE=RPi4 ARCH=aarch64 scripts/build kodi
```

The existing `my-build-kodi.sh` is also available. Binary addon recipes and their
patches are in `packages/mediacenter/kodi-binary-addons/`; they remain buildable
from this checkout using the normal LibreELEC build/addon tooling. Warmup stays
disabled unless explicitly enabled in the broker and Kodi advanced settings.

The host harness needs the paired broker checkout for its test server, not
LibreElec-dev. Building Kodi and its binary addons does not require either
companion repository.

## RPi probe without a C++ compiler

Copy [kodi-warmup-probe.py](../../tools/warmup-prototype/kodi-warmup-probe.py)
to `/storage/` on the RPi. Run from its SSH shell:

```sh
python3 /storage/kodi-warmup-probe.py --host jacinda.lan --route regional
```

The launcher invokes Kodi through `kodi-send`; the VFS test runs inside Kodi.
Kodi must be running with its event server enabled. No compiler or pip packages
are required on the target. Restart Kodi before one fresh test, with other
clients idle. The probe uses the public dash.js test manifest, checks the
advanced setting and ISA endpoint/token, prepares the native connection, waits
ten seconds, then fully reads the same manifest through the same route. Use
`--route direct` for listener 8100. Neither credentials nor settings are changed.

Read `/storage/warmup-probe-report.json` afterward. PASS requires correlated
`attached`, `promoted` and `completed` broker status events for one connection.
A successful foreground read without this evidence is UNVERIFIED. Lifecycle
events live in `/status`; do not rely on finding a separate diagnostic-log line
for each state. Kodi logs probe stages with `[warmup-probe]`. This tests the
transport handoff, not ISA/DRM playback or end-to-end channel startup.

The seven host logic tests use Kodi API doubles; actual target testing remains
necessary. Run `python3 -m unittest discover -s tools/warmup-prototype -p
test_kodi_probe.py` to exercise those checks.

Probe version 3 uses native `xbmcvfs.copy` for the foreground transfer. Kodi
21.3 Python `readBytes()` clamps reads to the reported size; compressed/chunked
responses can therefore appear empty even after a completed native transfer.
The manifest is copied to a private temporary directory and removed after
parsing. No Kodi or broker rebuild is needed for this probe-only update.

## 7+/Channel 4 integration

The `feature/isa-warmup-integration` branch adds Kodi patch 900.13 and IPTV
Simple revision 4. See [matched components and build](live-warmup.md).
Prepared lifetime is now selected by Broker routing (60 seconds by default,
5–120 seconds) independently of ordinary curlidletimeout.
