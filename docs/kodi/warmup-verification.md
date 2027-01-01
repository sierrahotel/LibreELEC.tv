# Warmup integration verification — 1 January 2027

Base: `feature/v4-kodi-routing` at `2e3478f8b7541c956cd42cb142145653976f4735`.
Source: LibreElec-dev `8d3c42480c5c5fa2592f2c4344135c017ef32d2c`.

- The 20 existing native patches/ISA recipe in `native-patches.json` match the
  development source's Git blob IDs. The new warmup patch is an exact copy.
- All 24 top-level Kodi package patches apply in filename order to the pinned
  Kodi 21.3 source. Existing upstream patches need line offsets; no rejected
  hunks or fuzz were reported. The warmup patch applies without offsets.
- BrokerWarmup.cpp, CurlFile.cpp, DllLibCurl.cpp and AdvancedSettings.cpp compile
  as native host objects after that full package patch queue is applied.
- The relocated host runner passes ASan/UBSan: original proof plus production
  integration runs 44 cases (43 pass, one helper-only case deferred), followed
  by all 11 cases passing against the exact helper extracted from the package
  patch, including the deferred case. The C++ clients are exact source copies.
- Kodi package shell syntax and runner Python syntax checks pass.

Host curl: 8.14.1, HTTP/1.1. LeakSanitizer was explicitly disabled because the
executor uses ptrace. Native object compilation is not a complete Kodi link.
The full LibreELEC/RPi image, target curl 8.6.0 runtime, provider playback and
latency improvement have not been built/measured here. The prototype remains
disabled by default and includes no automatic provider preparation coordinator.

Build inputs are carried directly in this branch. LibreElec-dev is a provenance
reference, not a build dependency. The host test harness alone requires the
paired hls-broker checkout.
