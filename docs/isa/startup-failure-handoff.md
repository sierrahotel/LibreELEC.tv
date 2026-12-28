# ISA .19: opt-in startup failure handoff

Patch 912 is a small provider-independent companion to .18. It leaves licence
processing, CDM policy, codecs, broker behavior and provider selection unchanged.
The calling addon can recover from a startup failure before presenting a terminal
ISA notification. The normal .16/.18 notifications remain the default.

## Contract

The caller generates a new random 32-character lowercase hexadecimal token for
each primary attempt. Before resolving playback, it creates:

`special://profile/addon_data/inputstream.adaptive/startup-failure-TOKEN.ready`

It passes this item property alongside any other configuration:

```json
{"internal_cookies":true,"startup_failure_token":"32-lowercase-hex-characters"}
```

The property name is `inputstream.adaptive.config`. The token value above is an
illustrative placeholder, not a valid token. ISA validates the actual token and
uses a fixed directory/basename. No caller-selected filesystem path is accepted.
There is no global setting and no output file without this explicit opt-in.

For initial licence HTTP 4xx failures, or the persistent output-restricted/
internal-error video-key failures handled by .18, ISA writes a small status file:

`special://profile/addon_data/inputstream.adaptive/startup-failure-TOKEN.json`

Example payload:

```json
{"version":1,"reason":"license_http","http_status":403}
```

Other reasons are `output_restricted` and `internal_error`, with http_status=0.
The file contains no URL, key ID, challenge, licence, cookie or account data.
A mutex serializes writers. A complete temporary file is closed and renamed
before the signal becomes visible. A short write, missing listener, invalid
token or any exception retains normal ISA notification behavior. HTTP 5xx does
not defer the notification through this channel.

A successful status write defers ISA's own error notification. It does not make
the failed request/key usable: the existing factory failure or decoder VC_ERROR
still reaches Kodi. The caller must remove the listener when A/V starts, when
recovery is cancelled, or before playing its final alternative. Later failures
then use normal ISA reporting. A crashed caller can leave files behind; random
per-attempt tokens are never reused. Files can be deleted when Kodi is stopped.
This is presence-based startup coordination, not a persistent queue or an
acknowledged delivery protocol.

## Kodi's separate dialog

Kodi Omega can expose failed startup as the same stopped callback used for a
user Stop. A matching ISA status lets the caller distinguish the demonstrated
failure without treating every pre-A/V stop as a reason to restart playback.
Kodi may also display its own generic playback error independently of ISA.
This patch does not hide or close Kodi dialogs.

The companion viwX implementation owns its retry. After a matching signal and
only when a valid SD item is prepared, it can close the standard Kodi startup
error whose localized heading/body match strings 16026/16027. It never closes
unrelated dialogs or does this during the final SD attempt. Unsupported skins or
late dialog timing can still require user dismissal; target UI validation is
necessary. This is not a guarantee of a gapless or entirely invisible retry.

## Validation and build

245 production key/decode assertions, 122 licence/factory/trace assertions and
nine status-writer checks pass, including default notifications and explicit
opt-in deferral. ASan/UBSan passes with leak checking disabled. The writer tests
use controlled Kodi adapters and real files, including missing/invalid tokens,
listener absence, complete/short writes and exceptions. Modified Widevine units
and CompKodiProps.cpp compile against the available real Kodi SDK. Patch
reconstruction and staging hashes are checked independently.

Clean and rebuild the addon in the matching full LibreELEC checkout:

```sh
PROJECT=RPi DEVICE=RPi4 ARCH=aarch64 scripts/clean inputstream.adaptive
PROJECT=RPi DEVICE=RPi4 ARCH=aarch64 scripts/create_addon inputstream.adaptive
```

Install `inputstream.adaptive-21.5.26.19.zip` before the project viwX 1.7.5.1
build. A new Kodi image is not required. Full linked addon/Pi builds and actual
provider/UI lifecycle tests remain outstanding. Test ordinary playback, HTTP
403 recovery, the Full HD restricted-key case, cancellation, another stream
starting, subtitles/resume, SD failure and an addon without opt-in.

ISA .18 remains preserved in published commit
`ea5b8c843b9ddf2436a771baadde4e176eb539f9`; .19 includes its behavior by default.
