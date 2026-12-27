# ISA .16: licence HTTP failure diagnostics and user feedback

Patch `909-license-failure-reporting.patch` adds two independent behaviours to
the pinned Omega non-Android Widevine implementation. It preserves .15 startup
work and leaves viwX/CUTVAM request preparation unchanged. No worker, proxy,
licence retry, stream-profile selection or Kodi patch is added. The .13
coordination experiment remains retired.

## Problem and scope

The viwX 1.7.5 logs for The Grinch show a parsed manifest followed by licence
HTTP 403, continued decoder creation and decryption failure. A CDM session ID
previously allowed the factory to accept an object even when the initial
licence exchange was explicitly rejected. This does not establish why ITVX
rejected it or prove that changing headers will fix it.

The existing HTTP error path logged the status and returned before reading the
body. No response-redaction code was hiding the provider explanation.

Revision .17 adds an independent [sensitive local HTTP trace](license-http-trace.md).
The safe diagnostics described below remain available and default off. The single
4 KiB read applies when the detailed local trace is disabled; when both are
enabled, the safe summary uses the already captured response prefix.

## Optional safe diagnostics

In ISA settings, under **Debug logging**, enable **Log safe license failure
diagnostics** (`debug.license.failures`). It defaults to false. The summary is
logged at error level, so Kodi debug logging is not required just for this
line. Leave **Save license data** disabled: that separate, pre-existing setting
writes sensitive binary material and is not needed here.

On a failed HTTP request only, the option makes one `ReadChunk` call with a
4 KiB buffer. It does not drain an unlimited body, read successful licences for
logging, or issue another request. Internal failures without an HTTP error
status do not read the body. The existing Kodi VFS timeout still governs this
optional read; the byte bound is not an independent wall-clock timeout.
With diagnostics disabled, the error path does not read the body.

The `[license-failure]` summary contains:

- Phase (`certificate` or `license`), HTTP status, bytes inspected, whether the
  buffer limit was reached, and whether reading failed.
- Explicit presence of Content-Type, User-Agent, Origin, Referer, Authorization
  and Cookie in the licence configuration. `not_explicit` does not mean Kodi
  supplied no default header. Another flag records whether ISA internal cookies
  are enabled; it does not assert that a matching cookie exists.
- Body format, a numeric error code of at most eight digits from known JSON
  code fields, and a recognized fixed error category. Nested `error` objects
  are inspected to a limited depth; malformed, oversized, binary or unfamiliar
  structures may remain unclassified.

No URL, header value, raw response/message, opaque error string, token,
correlation ID, challenge, licence or key is emitted by this new path. Message
classification returns fixed labels such as `expired`, `invalid_token`,
`unsupported_device`, `security_policy`, `entitlement`, `forbidden` or `denied`,
never provider-supplied text. These labels are diagnostic hints, not proof of
server policy. Unknown details are intentionally omitted. Unrelated existing
Kodi/addon debug logs may still contain sensitive data.

Illustrative output with an invented error code:

```text
[license-failure] phase=license http=403 bytes=84 limit_reached=0 read_error=0 internal_cookies=1 content_type=present user_agent=not_explicit origin=not_explicit referer=not_explicit authorization=not_explicit cookie=not_explicit body_format=json server_code=6007 category=denied
```

## Initial rejection and user notification

An explicit HTTP rejection (`status >= 400`) is recorded independently of the
session ID. During initial construction it closes the failed session, causing
the existing factory/InitializeDRM path to reject it and abort startup. The
factory queues one localized ISA error notification containing the HTTP status.
Kodi may additionally display its own generic playback error.

This happens even with diagnostics disabled. A missing key alone does not
trigger the new path: asynchronous CDM callbacks, skipped acquisition during
pre-initialization, and delayed keys remain valid. Failed renewal on an
already-playing session does not execute constructor cleanup or generate this
startup notification. Generic codec failures, HTTP-200 responses without the
required key, and transport errors without an HTTP rejection are not
comprehensively reworked here.

This prevents the demonstrated rejected-request path from continuing into
decoding. It cannot make a provider grant a licence or resolve device/profile
incompatibility. It does not copy media headers into licence requests or select
another provider stream variant.

## Local validation

The runner compiles production diagnostic, constructor, HTTP-failure and factory
bodies with controlled HTTP/CDM/Kodi doubles. No real CDM or licence server is
used. The parser and header-summary helper are included directly from the
production header.

```sh
python3 tools/isa-startup/run-license-failure.py \
  --source /path/to/patched/isa \
  --rapidjson-include /path/to/rapidjson/include
ASAN_OPTIONS=detect_leaks=0 python3 tools/isa-startup/run-license-failure.py \
  --source /path/to/patched/isa \
  --rapidjson-include /path/to/rapidjson/include --sanitize
```

The optional `--compare-ref <pre-fix-git-ref>` uses the original constructor,
factory and HTTP-failure source while retaining the diagnostic test helper. It
confirms that the original path fails the first HTTP rejection check. Only
this control requires an ISA Git checkout; normal tests and Kodi staging do not.

Forty new checks pass normally and under ASan/UBSan. The original control fails
at the expected check. The 108 existing regressions also pass: 17 metadata-record,
19 anchor, 33 download/transport, 21 first-media and 18 manifest-lock cases.
Both Widevine translation units compile against the available Kodi SDK.
Full addon linking and Raspberry Pi/provider validation remain outstanding.

## Build and target checks

Use the canonical LibreELEC package, now revision 16, and clean ISA so a prior
package's applied patches cannot mask new build inputs:

```sh
PROJECT=RPi DEVICE=RPi4 ARCH=aarch64 scripts/clean inputstream.adaptive
PROJECT=RPi DEVICE=RPi4 ARCH=aarch64 scripts/create_addon inputstream.adaptive
```

Install `inputstream.adaptive-21.5.26.16.zip` and restart Kodi. No Kodi image
rebuild is needed solely for this change.

1. With diagnostics disabled, try the affected viwX film once. A licence HTTP
   rejection should abort startup promptly and queue the status notification.
2. Enable **Log safe license failure diagnostics**, repeat once, and capture
   the `[license-failure]` line and surrounding startup/status lines. If the
   provider now succeeds, no artificial failure should be introduced.
3. Check a working viwX title, Channel 4/5 and iPlayer. Successful licence and
   playback paths should retain their existing behaviour.
4. Disable diagnostics after investigation. Keep licence-data saving disabled.
   Use the error category/code as evidence before altering viwX preparation
   or stream selection.

Return to the .15 addon and restart Kodi if target playback regresses.
