# Shared DASH live-start anchor — 21.5.26.8

Patch 905 replaces independent segment-count calculations for initial DASH live
startup with one presentation-time anchor per period. It retains the existing
non-DASH, timeshift, seek, representation-change and period-transition paths.
Later track openings with an existing playback timestamp retain their prior
behavior instead of returning to an old startup anchor.

## Selection

On the first eligible start, select a video timeline as the reference (the
current video representation when opening video; otherwise the first available
video timeline, or the current track for audio-only content). Subtract the
configured live delay from the last valid interval's end, then select the video
segment containing that time. Freeze its start as the common anchor.

Each startup track maps that anchor onto its own timestamp intervals and
timescale. DASH presentation-time offsets are normalized against the period
start; template timelines already incorporating period start are not shifted
twice. There is no division by the last segment duration to determine how many
segments to step back.

Audio permits a 50 ms forward boundary tolerance. This accommodates an AAC frame
boundary a few milliseconds after the video boundary without fetching a whole
extra segment of audio preroll. It is not a four-second segment adjustment and
does not rewrite sample timestamps. Different segment lengths still map by
presentation time rather than matching segment indices.

Timeline lookup is protected against manifest updates, and a period mutex
serializes anchor creation. Updates do not advance an established anchor. A new
period object owns independent anchor state. No additional worker or polling is
introduced, and no initialization-byte cache is added.

Short or sliding windows clamp to an available interval. Gaps choose the next
interval; an anchor beyond the retained end uses the final valid interval.
Empty/invalid timelines or zero timescales cannot establish an anchor. Clamping
cannot guarantee overlap when a provider's tracks have disjoint windows.

The selected index is converted to a predecessor because ISA subsequently calls
`GetNextSegment`. Index zero uses a null predecessor, preserving the first
segment rather than accidentally skipping it.

## Diagnostics

One startup debug entry per eligible track reports:

```text
[AS-n] Live start: anchor ... s, selected ... s, timescale ...
```

Compare the shared anchor and selected track times with the first media request
and Kodi's initial synchronization correction. Raw URLs, tokens and license
payloads are not added to this diagnostic.

## Validation

`tools/isa-startup/run-live-start.py` compiles the production `LiveStart.h`
functions with ISA's real segment container, period and common-attribute code.
The 19 cases cover the AAC rounding failure, small positive/negative audio
offsets, the tolerance boundary, unequal durations/timescales, presentation-time
offsets, large timestamps, advancing windows, gaps, short/invalid windows,
period isolation and actual container next-segment behavior.

```sh
python3 tools/isa-startup/run-live-start.py \
  --source /path/to/patched/inputstream.adaptive \
  --kodi-include /path/to/kodi/xbmc/addons/kodi-dev-kit/include
```

Native regression coverage is 19/19 for the anchor and 17/17 for initialization
record reuse. Address/undefined-behavior sanitizer checks cover the anchor
tests, with leak checking disabled in the traced executor. These tests do not
constitute a full addon build or real Kodi/CDM playback test.

Build/install `inputstream.adaptive-21.5.26.8.zip`, restart Kodi and repeat Channel
4, Channel 5 and Kayo. Check initial segment alignment, synchronization error,
rebuffering, audio selection, stopping and quality changes. The expected outcome
is consistent initial track selection; no measured startup saving is claimed
before the target capture.
