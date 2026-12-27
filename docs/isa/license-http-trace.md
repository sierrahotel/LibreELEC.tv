# ISA .17: explicitly enabled local licence HTTP trace

Patch `910-local-license-http-trace.patch` extends .16 diagnostics with a
separate sensitive local capture. It defaults **off** and changes no licence
request templates, provider profiles, broker policy, workers or retries. This
is the non-Android Widevine path used on LibreELEC; private file creation in
this diagnostic requires a POSIX host. No Kodi image patch is required.

The December 27 .16 captures reported HTTP 403, 185 JSON bytes and numeric code
190120 for The Grinch. The safe classifier omitted unfamiliar provider wording.
The purpose here is to retain that explanation and the prepared request for
inspection before changing viwX. The code does not assume a meaning for 190120.

## Enable, reproduce and disable

Build/install `inputstream.adaptive-21.5.26.17.zip`, then restart Kodi. In ISA
settings, **Debug logging**, enable **Save sensitive license HTTP trace locally**
(`debug.license.trace`). This is independent of **Log safe license failure
diagnostics**; both can be enabled together. Keep the older **Save license
data** option off unless separately needed: its CDM files are a different capture.

Play The Grinch once, then a known working viwX title such as Midsomer Murders
for comparison. Disable the local trace immediately afterward. Each certificate,
initial licence or renewal exchange while enabled creates a new directory:

```text
special://profile/addon_data/inputstream.adaptive/license-trace-<Unix-ms>-<random>/
```

On the usual LibreELEC profile this resolves to:

```text
/storage/.kodi/userdata/addon_data/inputstream.adaptive/license-trace-*/
```

The new main-log messages contain the local directory path or a fixed failure
message, never the captured URL, headers or bodies. The path is logged at INFO
level, so Kodi debug logging is not needed for this trace. Other existing Kodi
or addon logs can still contain sensitive data.

| File | Contents |
| --- | --- |
| `request.json` | Exchange ID, Unix milliseconds, phase, GET/POST, prepared URL, all explicit ISA header name/value pairs, internal-cookie setting, Kodi default user agent and body size/limit flags |
| `request.body` | Prepared binary body after ISA substitutions, before Kodi's `postdata` base64 transport option; empty for GET |
| `response.json` | Matching ID, completion time and elapsed milliseconds, returned HTTP status, effective URL, named response headers, body length and EOF/read-error/limit flags |
| `response.body` | Binary response bytes from Kodi VFS, before ISA response-template parsing or CDM processing; includes HTTP error responses |

Request files are saved **before** opening HTTP. Missing response files indicate
an unfinished exchange or failed trace write; they do not prove no response was
sent. An HTTP-open failure uses status -1, read_error=true, no EOF and no extra
body read. Successful and partially read responses are saved before ISA processes
them. A trace failure leaves the original HTTP failure/notification or normal
playback path in force. No request is retried for logging.

## Bounds and transport visibility

Each saved body is limited to **1 MiB**. Error-body reading stops at that bound,
at EOF, on error or on zero progress. At an exact bound without EOF, the limit
flag is conservative: the response might be exactly that size. A larger successful
response is already downloaded by the existing playback path; only its saved
copy is limited. Body sizes in `response.json` describe bytes available to this
capture, not a promised server body length. There is no additional diagnostic
wall-clock timeout: existing Kodi VFS timeouts apply. Detailed error reads can
therefore take longer than .16's single 4 KiB read when explicitly enabled.

When both diagnostics are enabled, the .16 safe classifier uses the prefix of
the same captured error body. It does not consume the response a second time.
When local tracing is disabled, the existing safe option retains its single
4 KiB read; with both options disabled, HTTP errors are not read for diagnostics.

This is an **ISA/VFS capture**, not a raw network packet trace:

- The request lists explicit licence headers, including the empty `Expect`
  override. The default user agent is recorded separately. Kodi may add or
  replace headers, apply cookies, follow redirects or use proxy settings.
  Internal-cookie enablement does not reveal which cookie was actually sent.
- Kodi's addon VFS API exposes header lookup by name, not enumeration. The
  response capture preserves duplicate values for this documented header set:
  `content-type`, `content-length`, `content-encoding`, `transfer-encoding`,
  `date`, `server`, `via`, `www-authenticate`, `retry-after`, `location`,
  `set-cookie`, `x-limit-video`, `x-request-id`, `x-correlation-id`, `request-id`,
  `correlation-id`, `traceparent`, `tracestate`, `x-amzn-requestid`,
  `x-amzn-trace-id`, `x-amz-request-id`, `x-amz-id-2`, `x-amz-cf-id`,
  `x-amz-cf-pop`, `x-azure-ref`, `cf-ray`, `x-cache`, `x-cache-hits`,
  `x-served-by`, `age`, `cache-control`, `pragma`, `expires`, `vary`, `allow`,
  `access-control-allow-origin`, `access-control-expose-headers`,
  `x-powered-by`, `x-error-code`, `x-error-message`. Unknown headers and
  intermediate redirect response headers are not available through this capture.
- Response bytes may already be decompressed/decoded by Kodi's transport.
  Elapsed time includes local request-file writes and HTTP delivery; it is not
  a server-only latency measurement.

If effective outgoing headers or redirect history prove necessary, Kodi's
existing debug/component logging for **libcurl** can record actual header
traffic. Unlike this local option, that logs in `kodi.log` and needs separate
sanitization; it suppresses HTTP body data. Do not enable it just to obtain the
local trace. Capturing those effective headers exclusively in private files
would require a separate Kodi transport change.

## Local handling and sharing

Directories are created atomically with permissions 0700 and random suffixes;
files are created exclusively with permissions 0600. Captures never overwrite
one another or use a remote VFS destination. Native POSIX file writes handle
short writes and interruptions. The parent ISA addon-data directory must exist.
Write failures produce a fixed log message; partly written files may remain.

Treat the whole directory as sensitive. It can contain signed URLs, account or
device tokens, Authorization/Cookie/Set-Cookie values, opaque binary challenges,
responses and provider identifiers. Inspect locally and sanitize a **copy**
before sharing. Remove token/credential values, cookie values, personal/device
identifiers, signed query values and sensitive URL path elements. Keep response
error wording, status, useful header names, sizes and timing where possible.
Do not publish binary bodies as part of a routine maintainer report; summarize
or omit them unless specifically needed and reviewed. No automatic sanitizer
can guarantee removal of opaque binary secrets.

There is no automatic expiry or per-session directory-count limit. Disabled
means no new captures; it does not delete existing files. After diagnosis,
delete the `license-trace-*` directories from ISA's addon-data directory. Do not
share the untouched Kodi data folder or commit captures to a repository.

## Build, checks and rollback

From the matching full LibreELEC checkout, clean ISA and build the addon:

```sh
PROJECT=RPi DEVICE=RPi4 ARCH=aarch64 scripts/clean inputstream.adaptive
PROJECT=RPi DEVICE=RPi4 ARCH=aarch64 scripts/create_addon inputstream.adaptive
```

The local regression runner covers the production private writer, HTTP-error
reader, safe classifier, initial rejection handling and factory, with fake
HTTP/CDM/Kodi interfaces and real temporary files. It checks default-off XML,
no reads/files when disabled, exact binary preservation, unique paths, 0700/0600
permissions, duplicate response headers, bounds, EOF/read/write failures,
successful-response capture without additional reads, and omission of sensitive
values from new log output. The original initial-rejection control still fails
at the expected check. Native and ASan/UBSan runs pass 121 checks; the 33 existing
startup/transport cases also pass. Modified Widevine/settings translation units
compile against the available Kodi SDK. Patch reconstruction, package syntax
and staging hashes are checked separately.

This does not constitute a full linked addon build, Raspberry Pi execution or
provider validation. On target, verify the disabled case first, then the failed
and working viwX titles with tracing enabled, and ordinary Channel 4/5/iPlayer
playback afterward with tracing disabled. Confirm the 185-byte error explanation
is retained and no new raw trace details appear in `kodi.log`. Return to the .16
addon and restart Kodi if this diagnostic causes a target regression.
