Revision 16 adds `run-license-failure.py`: 40 diagnostic/initialisation checks
with production helper, constructor, HTTP-failure and factory code plus controlled
HTTP/CDM/Kodi doubles. They also pass ASan/UBSan; the original code fails the
initial HTTP rejection control. Together with the existing suites, there are
108 startup regression cases plus 40 new checks. See
[licence failure scope and target checks](../../docs/isa/license-failures.md).

Revision 15 adds `run-manifest-lock.py`: 18 production updater/DASH phase and
merge cases with controlled HTTP/parser doubles, also passing ASan/UBSan with
leak checking disabled. Combined with the 90 active regressions: 108 native cases.
See [manifest locking](../../docs/isa/manifest-lock.md) for validation limits.

Revision 14 restores .12 source behavior. The active suites remain the 90
native transport, first-media, anchor and record cases. The .13 experiment-only
transaction/access tests and both coordination patches are excluded. See the
[retirement record](../../docs/isa/playback-initialization.md).

# ISA startup initialization: stage 1

Current package: **21.5.26.15**. It retains the .11 metadata window and adds
`907-first-media-priming.patch`. See [first-media-priming.md](../../docs/isa/first-media-priming.md)
and
[startup-concurrency.md](../../docs/isa/startup-concurrency.md).

`run-startup-download.py --source /path/to/patched/ISA` runs 33 cases against the
production window/pipe and LoopbackTransfer, including real local HTTP overlap,
exact origin request counts and cancellation. These passed natively and with
ASan/UBSan (`--sanitize`, leak checking disabled). Existing 19 anchor and 17
initialization-record cases also passed. Three affected production components
compile to native objects using actual Kodi/ISA/Bento4 headers. The eight-patch
stack applies cleanly. Full target addon build and playback timing remain pending.
The first-media runner adds 21 tests against actual AdaptiveStream worker/buffer
code with controlled HTTP delivery. Run `run-first-media.py --source ISA_SOURCE
--kodi-include KODI_SDK_INCLUDE --bento-include BENTO_INCLUDE`; add `--sanitize`
for ASan/UBSan. BENTO_INCLUDE must contain `bento4/Ap4.h`. These passed both ways
(leak checking disabled), giving 90 native cases across the four suites. Three
affected production components compile to native objects; all eight patches
reproduce the changed source. Full Pi addon linking/playback remains pending.

The stage-1 investigation below is a historical record of patch 903.

Status: source changes prepared for 21.5.26.7 and tested natively. Raspberry Pi
build and playback validation remain pending.

The [ISA developer guide](../../docs/isa/README.md) covers the wider architecture,
interfaces, routing, threading and the startup concurrency implementation.

## Repository ownership

Keep this first fix in the existing LibreELEC.tv ISA patch series. LibreELEC is
the canonical build and deployment entry point. The ISA source checkout used for
development is a work area, not an independently maintained published fork.

The change is based on the published `feature/v4-kodi-routing` branch at
`c5ed01deada0c3c5849acced1e0fbfb26fb68864`. It retains the upstream ISA source
and all three deployed broker patches, then adds
`903-startup-initialization.patch`. The separate
`904-isa-documentation.patch` adds source comments without changing executable
code. The package revision becomes 7, producing ISA addon version `21.5.26.7`
when built.

For sustained ISA development, a dedicated ISA fork can become the sole source
of ISA changes, with LibreELEC pinning an immutable commit and matching source
archive checksum. At that transition, remove the equivalent patches from
LibreELEC and retire their staging copies. Do not maintain the same change both
in a fork and as a separately edited patch.

Use this updated LibreELEC package directly. The older hls-broker preparation
script still stages package revision 6; it is not the deployment entry point for
this trial.

## Cause and change

`CPeriod::InsertPSSHSet` finds matching initialization metadata, but when its
usage count is positive the existing `else` branch appends a duplicate record.
DASH representation parsing calls this method once per representation.
`CSession::InitializeDRM` subsequently processes each resulting record. When
metadata must be extracted from a stream, each duplicate can trigger another
temporary stream using the same selected representation.

The patch reuses matching active records and increments their usage count.
Matching also requires the same adaptation-set object and encryption mode.
The existing metadata comparison continues to distinguish media types, PSSH
data, key identifiers and IVs. URL-based sessions retain their existing separate
record behavior, and the reserved unencrypted entry remains separate.

The functional startup fix is limited to playlist initialization-record management in
`src/common/Period.cpp`. It introduces no download cache or additional threads.
It leaves license acquisition and the cryptographic implementation intact.

## Expected effect on the supplied capture

In latnc3, Channel 5 creates eight temporary video streams that download the same
1,484-byte init URL, then downloads it once more when the selected video opens.
This source fix is expected to reduce the eight temporary probes to one. The
seven redundant probe downloads took 2.723 seconds in that capture.

The final selected-stream initialization download remains, as do initialization
probes for distinct audio tracks. The roughly 3.5 seconds previously measured for
all repeated selected video/audio fetches is therefore not the expected saving
from this patch alone. Actual startup improvement must be measured on Kodi.

Channel 4 and Kayo should be included in target regression testing for normal
startup and subsequent quality changes; their supplied logs do not show the same
repeated init downloads.

## Local validation

The test runner compiles the actual ISA `Period.cpp`, `CommonSegAttribs.cpp` and
`CommonAttribs.cpp`, with their real playlist headers and upstream Kodi test
stubs. It does not duplicate the insertion algorithm in a model.

17 cases cover matching representations, missing metadata, distinct adaptation
sets, media types, key IDs, PSSH data, IVs, encryption modes, URL-based sessions,
reserved entry zero, reference-count release/reactivation, removal of every
representation referring to an invalid record, period isolation, interleaved
records, and eight video renditions with two distinct audio tracks.

Run against the ISA source after the LibreELEC patch series is applied:

```sh
python3 tools/isa-startup/run-regression.py \
  --source /path/to/patched/inputstream.adaptive \
  --kodi-include /path/to/kodi/xbmc/addons/kodi-dev-kit/include
```

To demonstrate the pre-fix failure, add `--compare-ref REF`, where REF is a Git
ref in that ISA checkout before patch 903. Add `--sanitize` for AddressSanitizer
and UndefinedBehaviorSanitizer. In a traced container where LeakSanitizer cannot
run, set `ASAN_OPTIONS=detect_leaks=0`; this does not perform leak checking.

Recorded local results:

- Original code: 12/17 cases passed; five assertions reproduced the duplication.
- Patched code: 17/17 passed.
- AddressSanitizer and UndefinedBehaviorSanitizer: 17/17 passed with leak checking
  disabled because this executor uses tracing.
- Fresh application of patches 900, 901, 902 and 903: clean, and produced the
  exact `Period.cpp` used in testing.
- Package shell syntax and Python runner compilation: passed.

Compiler: GCC 14.2.0, x86-64. Kodi SDK checkout:
`a3a448d26b8d560a65655dab2cd122994dc4e146`.
Upstream ISA: `23408503aa0330e5b731977f451bbacf32992e4f`, tag
`21.5.26-Omega`. The local validation source and package work areas contain the relevant files
retrieved from verified upstream blobs and the published LibreELEC package;
they are not full LibreELEC build trees.

This is native playlist-code regression coverage. A full ISA build, DASH parser
suite, CDM playback, Raspberry Pi execution, and live startup timings were not
run here.

## Target validation

Apply the package change to the full LibreELEC checkout and build:

```sh
PROJECT=RPi DEVICE=RPi4 ARCH=aarch64 scripts/create_addon inputstream.adaptive
```

Install `inputstream.adaptive-21.5.26.7.zip` and restart Kodi. Repeat Channel 4,
Channel 5 and direct Kayo starts. Check init-request counts, addon-to-demuxer and
renderer timings, normal license success, quality changes, and channel changes.
Then test several clients starting regional channels together while another
client continues playback. Record CPU usage on the Intel broker and Pi 3B+
3proxy host alongside the Kodi logs.

Return to revision 6 if the target tests reveal a regression. Continue with
remaining initialization reuse or bounded parallel fetching only after this
stage has been assessed on the clients.

## Licence diagnostics and local trace (.17)

See [the local trace guide](../../docs/isa/license-http-trace.md) for scope and
provider checks. Run `run-license-failure.py` with `--source` pointing to patched
ISA and `--rapidjson-include` pointing to RapidJSON headers. Add `--sanitize`
for ASan/UBSan (`ASAN_OPTIONS=detect_leaks=0` where leak checking is unavailable).
The runner includes the production private trace writer and extracts the actual
error-reader, safe reporter, constructor, HTTP-failure and factory bodies.
It checks real temporary files; no licence server or real CDM is involved.

## Persistent CDM video-key errors (.18)

`run-key-failure.py --source /path/to/patched/isa` exercises production key
tracking, callback and complete video-decode bodies, with controlled CDM output
and time. Add `--sanitize` for ASan/UBSan or `--compare-ref <.17-source-ref>`
for the original-code regression control. See
[scope and target checks](../../docs/isa/cdm-key-failures.md).

Revision 19: `run-startup-signal.py --source /path/to/isa [--sanitize]` checks
the production status writer against controlled Kodi adapters and real files.
The existing key/factory runners now check default notifications and opt-in
notification deferral as well. See the startup failure handoff guide.
