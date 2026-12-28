# ISA .18: report persistent unusable video keys

Patch `911-cdm-key-failure-notification.patch` adds a localized Kodi error
notification for the demonstrated HTTP-200/blank-playback case on the Omega
non-Android Widevine video decode path. No debug option is required. It observes
CDM results without altering licence requests, key statuses, output protection,
provider profiles, workers, retries or broker behavior.

## Evidence and behavior

The Grinch's Full HD attempt received HTTP 200 and a complete 666-byte licence
response. The key required by both manifest tracks was reported as output
restricted (CDM status 3), internal error (1), then output restricted again.
The decoder repeatedly returned kNoKey. The working ITVX and Channel 4 controls
reported usable (0). HTTP success and a populated key list alone were therefore
insufficient to establish playback readiness. This evidence does not identify
which particular device/output requirement caused the restriction.

The new status tracker records key IDs and their latest CDM status under a
mutex. Only a real video sample with a key ID can start the two-second monotonic
grace period, and only when decoding returns kNoKey/kDecryptError for that same
key while its recorded status is output restricted or internal error. Capability
probes and asynchronous status callbacks never start the timer or notify.

A usable, pending or other non-target status clears that key's timer. Successful
decode or kNeedMoreData also clears it. Missing/unknown keys, expiry, release,
downscaling and generic codec errors are outside the new terminal decision.
Different key IDs have independent grace periods, avoiding accidental failure
of a newly selected key based on another key's earlier error.

If a matching failure is still observed after the grace period, ISA queues one
QUEUE_ERROR notification with one of these localized messages:

- “Playback failed: the DRM license restricts the required key on this device or output.”
- “Playback failed: the DRM module reported an internal error for the required key.”

It returns VC_ERROR to Kodi's video codec caller, rather than continuing the
kNoKey/VC_EOF loop. Subsequent calls on that decrypter return VC_ERROR without
another CDM decode, repeated message or notification. The failure remains latched
until a new decrypter is created; restarting playback creates a fresh attempt.
Kodi owns subsequent decoder fallback/teardown: this patch does not directly
invoke a player stop or promise a modal dialog. The notification API is the same
as .16's initial HTTP rejection handling.

## Scope and limitations

The .16 HTTP rejection notification remains unchanged. The new path additionally
covers a persistent policy/key failure on real CDM video decoding, including the
observed Full HD case. It does not comprehensively handle audio-only playback,
all software sample-decryption paths, missing callbacks, arbitrary HTTP-200
responses or every CDM error. It adds no policy workaround or automatic profile
fallback. A transient restriction resolving within the grace period can recover;
a persistent restriction is reported rather than silently treated as success.
One notification is permitted per decrypter, not a global notification shared
across Kodi clients. Detailed files from .17 remain separately opt-in.

## Validation and target checks

`tools/isa-startup/run-key-failure.py` compiles the production tracker and extracts
the actual AddSessionKey callback and complete DecryptAndDecodeVideo body. HTTP,
CDM output, codec buffers and monotonic time are controlled by doubles. No real
licence server, challenge, licence payload or decryption key is used.

```sh
python3 tools/isa-startup/run-key-failure.py --source /path/to/patched/isa
ASAN_OPTIONS=detect_leaks=0 python3 tools/isa-startup/run-key-failure.py \
  --source /path/to/patched/isa --sanitize
```

Use `--compare-ref <.17-source-ref>` in an ISA source Git checkout to demonstrate
that the original decode/callback path fails the notification regression check.
244 assertions pass normally and under ASan/UBSan, including repeated-call
suppression, recovery, missing/pending keys, independent keys, empty drain
packets, status timing and concurrent callback/reader access. This is not a
ThreadSanitizer run. The existing 121 licence diagnostic/initialisation/private
trace assertions also pass. The modified Widevine unit compiles against the
available real Kodi SDK. Patch reconstruction and staging hashes are checked.

Clean/build ISA in the matching full LibreELEC tree:

```sh
PROJECT=RPi DEVICE=RPi4 ARCH=aarch64 scripts/clean inputstream.adaptive
PROJECT=RPi DEVICE=RPi4 ARCH=aarch64 scripts/create_addon inputstream.adaptive
```

Install `inputstream.adaptive-21.5.26.18.zip`, restart Kodi, and try the affected
Full HD Grinch profile. If the same CDM restriction persists, expect one error
notification after approximately two seconds of actual failed video decoding,
a fixed summary log and no ongoing per-frame kNoKey flood from that decrypter.
Check the original HTTP-403 case, successful Midsomer/Channel 4 playback,
stop/restart and quality/period changes. Native tests do not establish target
UI visibility or full playback teardown. Full addon linking, Pi build and
provider validation remain outstanding. Roll back to .17 and restart Kodi if
target behavior regresses.
