# Retired initialization-byte-cache trial: revisions 9–10

**Removed in revision 21.5.26.11.** The current implementation is described in
[startup concurrency](startup-concurrency.md). The record-reuse fix in patch 903
and live-start anchor in patch 905 remain active; this rollback removes only the
later HTTP response-body cache and its retention diagnostics.

Revision 9 introduced 16-entry, 2 MiB, ten-second session-local retention, subject
to shorter server freshness and conservative context/response policy. Revision
10 explained rejection reasons without changing those rules.

The supplied Channel 5 captures showed no stores/hits. Every revision-10 init
response lacked an explicit public directive required by our Kodi VFS guard and
advertised max-age=1. Selected-video playback reopened about 3.22 seconds after
the probe completed, beyond that freshness lifetime; audio reopened about 0.93
seconds afterwards. Relaxing the public guard alone could not reliably produce
the predicted saving. Patches 906–907 from that trial, its implementation header
and its 113 cache/helper tests were therefore removed from the active build.

The trial is preserved in Git history at
[LibreELEC.tv revision 10](https://github.com/sierrahotel/LibreELEC.tv/tree/3b66b4e0c9372ba1810e93e1e0166457b8c71ab1).
Its tests passed, but that establishes helper correctness rather than a measured
startup improvement for the supplied provider workload.

The replacement streams each original response directly to its intended probe.
It does not retain bytes for a later playback request or extend HTTP freshness.
