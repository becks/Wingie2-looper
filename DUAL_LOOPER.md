# Wingie 2 — Two Asynchronous Loopers

Each mono input feeds an independent looper followed by the original resonator for
that channel; each side's output (resonator plus dry signal) then goes through a stereo
pan (see the README; by default left stays hard left and right hard right). A side's looper
can instead sit after the resonator and pan (CC 88), recording and playing that output
channel while the resonator keeps sounding the live input at full level. The resonator
modes, notes, and controls remain unchanged. The looper is an additional processing
layer, not a new selector mode. It can be controlled over
TRS MIDI using the configured left and right channels (normally 1 and 2); the Both
channel controls both loopers. Disable MPE in the USB configuration to access these
CC messages.

Essential controls are also available from the front panel. Hold both Mode buttons
and use the note keyboard on the desired side: C starts a new recording, C# switches
to playback, D enables overdub, D# returns to bypass while preserving the loop, and
holding E for one second clears the loop. A looper gesture suppresses the normal mode
change and save actions associated with the Mode buttons. Holding both Mode buttons
for three seconds without pressing a note continues to save preferences normally.
With the looper latch on (toggled by holding both B keys at power-on, red for on and white
for off, or by Looper Latch in the configuration page; saved), a tap of both Mode buttons
locks the looper layer instead of changing both sides' modes, and another tap unlocks it.
While locked, the keys give the commands below without holding Mode, including the E, F, F#,
G and A holds, and both LEDs flash red for 120 ms every 1.2 s (white in Bar mode). Holding a
single Mode button still sets threshold or gain, and its tap still changes that side's mode.
While holding both Mode buttons, F and G move that side's loop speed one step down or
up through pure-ratio fourths, fifths and octaves (1/4, 1/2, 2/3, 3/4, 1, 4/3, 3/2, 2);
holding F or G for half a second jumps an octave from the current speed instead (within
0.25–2×), and F# returns to 1×. Holding F# for half a second cycles the side's speed
mode: varispeed (tape: pitch and duration together), pitch (the speed shifts pitch, the
loop keeps its length) and stretch (the speed changes tempo, the pitch is kept); the LED
blinks seven times, white, purple or yellow. G# lowers and A#/B♭ raises that side's
loop level in approximately 6% steps. B toggles reverse playback. Holding C# for half a
second steps the gate mode off → hold → one-shot → trigger (the press still starts
playback; six blinks: white, red, yellow, purple);
holding G# for half a second moves the loop before or after the resonator (the level step of
the press is undone; six blinks, yellow before, purple after). See the README for both.

### Note loopers

Each side also has a panel key looper. While holding both Mode buttons, A starts
recording that side's note keys; release the Mode buttons and play normally. Hold both
Mode buttons and press A again to close the loop: its length is the time between the two
A presses, and playback starts immediately. During playback, A stops the sequence and
the next A restarts it from the beginning. Holding A for one second clears it; a new A
then records again. Up to 256 key presses per side are stored, and a full buffer closes
the loop by itself.

Recorded keys are replayed at the current octave, so the octave selector transposes
a running sequence. They follow the side's current mode: Poly and Ratio cycle voices,
String, Bar and the other pitched resonator modes set the note without changing the tap sequence, and Cave mode neither
records nor replays keys (its keys edit resonator mutes). Only panel keys are recorded,
not incoming MIDI notes, and sequences are lost at power-off. The note and audio loopers
run independently and are not synchronized.

### Keys play the loop

A per-side setting chooses what the note keys and MIDI notes play: the resonator (default,
as above), the audio loop, or both (`set_param` `key_target` 0–2, CC 95, the configuration
page's Keys Play, the Loop Monitor or norns; saved with the other settings). With the loop,
a key sets the loop speed to 2^(semitones/12): the panel's C with the octave switch in the
middle is the recording's own pitch, so the panel spans −12 to +23 semitones (0.5–3.8×);
MIDI notes count from the side's panel C (MIDI 48 left, 60 right) and clamp to 0.25–4×. Key
transpositions are the only way past 2×: CC 81, the steps and the panel jumps stay within
0.25–2×, and a step up from above 2× stays put. The speed mode applies as usual (varispeed,
pitch with the two grain heads, or stretch). The octave switch re-applies the last panel key,
and replayed note loops transpose the loop like live keys. With Loop the keys leave the
resonator and its tap sequence alone; with Both they do both. Cave keys keep editing mutes,
and MPE zone notes stay on the resonator. `loop_status` reports the setting as `kt`;
`hello` advertises `key_target`.

| CC | Function | Value |
|---|---|---|
| 80 | State | 0 bypass/stop; 1 new recording; 2 playback; 3 overdub; 4 clear |
| 81 | Speed/pitch | 0 approximately half speed; 64 normal; 127 approximately double speed |
| 82 | Loop level | 0–127 |
| 83 | Material retained during overdub (sound on sound) | 0–127; default approximately 80% |
| 84 | Cross-feedback during overdub | 0–127 = 0–25% of the opposite output |
| 85 | Reverse | 0–63 forward; 64–127 reverse |
| 86 | Speed step | 0–127 in eight bands of 16: 1/4, 1/2, 2/3, 3/4, 1 (64), 4/3, 3/2, 2 |
| 87 | Speed mode | 0–42 varispeed; 43–85 pitch (length kept); 86–127 stretch (pitch kept) |
| 88 | Loop position | 0–63 before the resonator; 64–127 after it |
| 89 | Gate mode | 0–31 off; 32–63 hold; 64–95 one-shot; 96–127 trigger (keys and notes play the loop from its start; before v4.30-duallooper.14: 0–63 off, 64–127 on) |
| 90 | Playback window start | 0–127 = 0–100% of the recording |
| 91 | Playback window end | 0–127 = 0–100% of the recording |
| 92 | Side filter type | 0–31 off; 32–63 low pass; 64–95 high pass; 96–127 band pass |
| 93 | Side filter cutoff | 0–127 = 20 Hz–16 kHz, exponential |
| 94 | Side filter resonance | 0–127 = 0–100% |
| 95 | What the note keys play | 0–42 resonator; 43–85 loop (transposed); 86–127 both; saved |
| 96 | What the side filter shapes | 0–63 the whole side; 64–127 the loop only |

SOS (sound on sound, CC 83) is the share of the existing loop kept on each overdub pass:
at 0% each pass replaces the loop, at 100% nothing fades. It is set per side, is not
saved, and returns to 80% at power-on. Besides CC 83 it can be set from the Loop Monitor
(below) or over USB serial with `set_param` `sos` (0–1 in 0.01 steps, clamped).

Send CC80=1 on channel 1, then CC80=2 to close loop A. Repeat on channel 2 with a
different duration for loop B. CC80=3 adds the live input and feedback to the existing
loop. CC80=0 preserves the loop but returns to the live input. Recordings are volatile
and disappear when the instrument is powered off.

Audio is stored as 8-bit G.711 μ-law at 4.9 kHz while the codec and DSP continue to run
at 44.1 kHz. Companding gives quiet and medium-level material more resolution than
linear 8-bit PCM without increasing memory use. Each stored sample is the average of
nine input samples, and playback is linearly interpolated. Loop memory is allocated as
2 KB chunk pairs (one chunk per side) spread across the internal-RAM heap regions, so
small heap fragments are used too. While the chunks are taken, one 12 KB block is held
and then freed, so the audio and control task stacks created afterwards always find
contiguous room; another 8 KB stays free for runtime use (about 9 KB remains free while
running). The firmware
links neither WiFi nor Bluetooth (not even `btStop()`), so the core releases the
Bluetooth controller reserve and the WiFi statics are not included. The measured
180,224-byte allocation (44 chunks per side) provides approximately 18.39 seconds per
side (17.55 s up to v4.30-duallooper.6); the boot log prints the actual figure on a
`LOOPER_MEM allocated=` line. PSRAM is not
available on the tested unit. Recording automatically switches to playback when the
buffer is full; that side's LED then blinks red/white for about 0.75 s. During playback
and overdub, the LED flashes purple (white in Cave mode) for about 120 ms each time the
loop restarts. If allocation fails, the signal remains in bypass. Cross-feedback uses the previous 64-sample output block and includes the
configured dry/wet mix. Loop boundaries use a short fade. In varispeed, speeds other than
1× also change pitch. Pitch and stretch modes read the loop with two grain heads (~65 ms,
half a grain apart, triangular crossfade): in pitch mode the play position moves at 1× and
the heads at the speed; in stretch mode the play position moves at the speed and the heads
at 1×. The grains are computed every second audio sample and interpolated, since the
loop holds nothing above ~2.4 kHz. During overdub the live input is averaged and written once
per low-rate buffer position. In playback and in overdub the loop replaces the live input,
unless `looper_live_input` (shared, 0/1, configuration page or Loop Monitor; saved, off by
default) is on: then the input is mixed in at -6 dB with the loop (in playback without being
recorded), on both sides, so new overdub material is heard immediately. Before
v4.30-duallooper.15 overdub always mixed the input in at -6 dB. After the resonator
(`looper_post`, per side, 0/1, CC 88 or Loop Monitor; runtime only) the input is that side's
output channel and always passes at unity, in every state.

In gate mode (`looper_gate`, per side, 0 off, 1 hold, 2 one-shot, 3 trigger, CC 89, the
Loop Monitor or norns; runtime only) playback is multiplied by a gate, ramping in ~1 ms. Each
new panel key (not in Cave mode), MIDI note on the side's channel (or the Both channel) or
note looper replay asks for a restart: the gate fades to silence (~2 ms), the play position
jumps to the loop start (the end in reverse) and the grain heads are re-placed. In hold the
gate stays open while a key, note or replay holds it. In one-shot it also closes when playback
wraps, so the loop (or its window) plays once; in trigger only the wrap closes it, whatever
the release. Entering one-shot or trigger waits for a key. Only playback is gated; overdub
stays audible. Notes taken by MPE do not gate the loop. `hello` advertises `gate_modes`;
older firmware takes `looper_gate` 0/1 only.

The random playhead (`looper_random`, per side, 0 off, 1 trigger, 2 timed, with
`looper_random_ms` 20–5000 ms for timed, default 250; Loop Monitor; runtime only, no MIDI CC)
jumps the play position to a random frame of the window with the same fade as a gate restart.
In trigger every key, note or replay that would restart the gate jumps instead, whether gate
mode is on or off (with gate mode on it replaces the jump to the loop start); each Tap
Sequencer step (String/Bar, advanced by the input) jumps too, without touching the gate. Timed jumps on
its own every interval. Jumps happen in playback only; recording and overdub never move.
With `looper_random_dir` 1 (per side, runtime only) each random jump also flips a coin for
the direction: the side then plays its Reverse setting as set or inverted, from the next audio
block, until the next jump; turning it off plays the set direction again. `loop_status`
reports it per side as `r: [mode, ms, random direction, flipped]`.

The playback window (`looper_start` and `looper_end`, per side, 0–1 of the recording in
1/10000 steps, CC 90 and 91 in 1/127 steps, Loop Monitor or norns; runtime only) chooses the
part of the recording that plays. It is not destructive: the whole recording stays in memory
and widening the window brings it back. Playback, reverse, the pitch and stretch grains, the
edge fades and the gate restart all run inside the window, and overdub writes only inside it.
The firmware keeps it at least 64 frames (~13 ms) long, moving the end (or the start, at the
end of the recording) when the edges are closer or crossed. Moving an edge while the play
position stays inside the window does not disturb it; when the position falls outside, the
loop fades out (~2 ms, as a gate restart) and starts again from the window start (the end in
reverse). A new recording or clear resets the window to the whole loop. `loop_status` reports
it as `a[11]` and `a[12]` (shares of the length).

Each side also has an output filter (`filter_type` 0 off, 1 low pass, 2 high pass, 3 band
pass; `filter_cutoff` 20–16000 Hz; `filter_resonance` 0–1; per side, CC 92–94, Loop Monitor or
norns; runtime only, off at power-on). It is a state-variable filter (12 dB/octave; low and
high pass from Q 0.5 to ≈ 6.7, without self-oscillation; band pass at unity gain in its centre,
narrower, from Q 1 to 10) applied last,
after the resonator, the dry signal, pan and the loops, so it shapes everything the side
plays. It acts on the output channel (A left, B right), which is the side as long as pan
keeps the sides apart (the default). The cutoff glides over ~30 ms and type changes
crossfade over one block, so moving it does not click. `loop_status` reports it per side as
`f` = [type, cutoff, resonance, target]; `hello` advertises `side_filter`.

`filter_target` (per side, CC 96, runtime only, 0 at power-on) chooses what the filter shapes:
0 the whole side as above, 1 the loop's playback only. With 1 the loop engine hands its
playback to the filter separately from the input it passes through, so the resonator, the dry
signal and the live input (or overdub monitoring) stay unfiltered. With the loop after the
resonator (`looper_post` 1) the filtered playback is mixed into the side's output; before it,
the loop is filtered before it reaches the resonator, which then rings with the filtered loop.
While the loop is empty, stopped or recording, the filter does nothing. `hello` advertises
`filter_target` (v4.30-duallooper.15 and later); `f[3]` reports it.

### Master low cut and compressor (codec)

The AC101 codec has a digital processing block on its DAC path (user manual v1.1, 11.14): a
first-order high pass and a dynamic range controller (DRC) on both output channels. They work
on the final output (resonators, dry signal, loops, pan, side filters), after everything the
ESP32 computes, so they cost no audio time. Shared `set_param` names (runtime only, off at
power-on): `master_low_cut` (0 off, else 20–1000 Hz, -3 dB point, 6 dB/octave),
`comp_threshold` (−40–0 dBFS of the 10 ms RMS), `comp_ratio` (1 off, 2–20 for n:1),
`comp_makeup` (0–12 dB, the DRC's static-curve offset), `comp_attack` (1–200 ms, gain going
down) and `comp_release` (10–2000 ms). `loop_status` reports them as `md` = [low cut,
threshold, ratio, makeup, attack, release, mono bass]; `hello` advertises `master_dynamics` (v4.30-duallooper.15 and later). The control
task writes them to the codec over I2C (coefficients in `Wingie2/master_dynamics.h`, checked
against the manual's examples in `tests/host/master_dynamics_test.cpp`). The codec cannot
report the DRC's gain, so the Loop Monitor's Comp GR row estimates it from the output levels
with the same settings. The Loop Monitor's output meters read the signal before the codec, so
they do not show the low cut or the compression.

`mono_bass` (0 off, else 40–300 Hz; runtime only) is computed by the ESP32, last on its output
(after the side filters, before the codec): the side signal (L − R) / 2 goes through a 12
dB/octave Butterworth high pass at that frequency while the mid (L + R) / 2 is untouched, so the
bass below it comes out in the centre and the stereo image above it is kept. One filter per
block; switching it on or off crossfades over one block (`Wingie2/mono_bass.h`,
`tests/host/mono_bass_test.cpp`). It is the 7th value of `md`; firmware without it reports six.
The output meters include it.

Limitations: continuous speed (beyond the panel, Loop Monitor and norns steps) and
cross-feedback still require MIDI (SOS can also be set from the Loop Monitor, and loop level
over serial with `looper_level`, as the norns script does); there is no MIDI clock
synchronization, audio persistence, or automatic pitch modulation.

## Loop Monitor

`Tools/loop_monitor.html` shows both loopers live over USB serial (`loop_status`): audio
loop waveform, position, length, speed, level, direction and SOS, the note loop, panel
keys and controls, the looper latch (`latch` 0–2 in `loop_status`: off, on, on and locked), live input during playback (`live` 0/1), and input/output levels (scrolling waveform plus a dot meter, -48 to 0 dB with a 1 s peak dot, red while clipping). Its only controls are each side's Mode select (`set_param` `mode`, 0–18; options above 4 hidden
without the `resonator_modes` capability in `hello`), Pan and
SOS sliders, speed mode buttons (`set_param` `speed_mode`, 0–2) and speed step buttons
(`set_param` `speed_step`, 0–7), After resonator and Gate toggles (`set_param`
`looper_post` 0/1 and `looper_gate` 0–3, the Gate button stepping through the modes with
`gate_modes`; `loop_status` `a[9]` and `a[10]`; hidden without the
`looper_routing` capability), a Reverse toggle (`set_param` `looper_reverse` 0/1, as CC 85
and the panel's B; `loop_status` `a[6]`; shown with the `looper_reverse` capability), and the
Looper latch and Live input in playback checkboxes
(shared `looper_latch` and `looper_live_input`), written with `set_param`. Open it from disk in desktop Chrome or Edge.
Pan and SOS require v4.30-duallooper.6 or later and the speed steps v4.30-duallooper.7 or
later (advertised as the `speed_steps` and `speed_modes` capabilities in `hello`), and the looper
latch v4.30-duallooper.8 or later (hidden when `loop_status` has no `latch`) and live input
v4.30-duallooper.9 or later (hidden without `live`); the rest works from v4.30-duallooper.5.
The looper latch itself (boot B+B, the configuration page field) is new in v4.30-duallooper.8,
live input during playback in v4.30-duallooper.9, the resonator modes in v4.30-duallooper.10,
the loop position and gate mode in v4.30-duallooper.11, the playback window in
v4.30-duallooper.12 (advertised as the `looper_window` capability; drag its edges on the
waveform, double-click or Whole loop to reset), the side filter in v4.30-duallooper.13
(Off/LP/HP/BP buttons, Cutoff and Res sliders under each side's header; a Loop only toggle,
`filter_target`, with the `filter_target` capability). Each side also has a
Volume slider (`set_param` `volume`, as the panel knob, which takes over again when moved) and
the loop Level becomes a slider (`looper_level`, with the `looper_level` capability).

Two per-side `set_param` names have no Loop Monitor control but are used by the norns
script (below): `looper_state` (as CC 80: 0 bypass/stop, 1 new recording, 2 playback,
3 overdub, 4 clear; values outside 0–4 are refused with `invalid_parameter`, so a bad value
can never clear a loop) and `looper_level` (as CC 82: 0–1, stored in 1/127 steps in the
same variable the panel's G#/A# level steps use). Both are runtime only, new in
v4.30-duallooper.11 and advertised as the `looper_state` and `looper_level` capabilities in
`hello`.

## norns

[`Tools/norns/wingie_monitor`](Tools/norns/wingie_monitor/README.md) is the Loop Monitor on
norns, over the same serial protocol: both loops on the screen, one LOOP page per loop with
record / play / overdub / stop on K2 and K3 (`looper_state`) and the playback window on E2
and E3 (`looper_start`/`looper_end`), and the Loop Monitor controls plus loop level
(`looper_level`), the window and line input mono/stereo on a CTRL page. Opening the port from
norns does not reset the Wingie2, so loops recorded before connecting are kept. The same
folder is also a norns mod, with the same pages in the system menu next to any other script.
Its controls are also norns params (PARAMS → WINGIE2), so a MIDI controller plugged into
norns can drive them with norns' MIDI learn; with the mod, the mappings follow from script
to script.

## CPU headroom

The Faust resonators use about 80% of the audio task's block time, and audio glitches
appear near 92%. The loop engine therefore processes whole 64-sample blocks with the
hot state in locals, decodes stored frames only when the read position moves, and
computes the speed step once per block. The engine header is compiled at `-O2` (the sketch
default is `-Os`), and the plain and grain paths are separate template instances. With
both sides overdubbing, measured averages are about 293k cycles per block in varispeed
and 308–310k in pitch or stretch at 2× (budget 348k, glitches near 320k). The resonator
envelope adds about 4.6k cycles per block (two per-sample smoothers in the Faust code; the
ADSR itself runs once per block in `LooperDSP`): a per-sample Faust ADSR measured about 14k
and cost a looper chunk pair of heap, so keep new per-sample Faust work and new Faust
controls to a minimum. Building with `-DLOOPER_PROFILE=1` (for example
`--build-property compiler.cpp.extra_flags=-DLOOPER_PROFILE=1`) prints a `LOOPER_PROF`
line every two seconds with average and peak cycles per block, total and looper-only,
against the budget.

## Build

Follow `AGENTS.md`: install ESP32 Arduino Core 2.0.4, MIDI Library, and Adafruit
AW9523, then run:

```
arduino-cli compile --fqbn esp32:esp32:esp32 --libraries Libraries Wingie2
```

The looper is not part of the Faust DSP: it is implemented in the C++ architecture
through `LooperDSP`. The looper-era changes to `Wingie2.dsp` are the post-resonator
pan (`pan0`/`pan1`) and the resonator envelope gain (`eg0`/`eg1`, written by `LooperDSP`).
Regenerate with Faust 2.59.6 (the version of the committed output; later versions generate
different code) and replace only the section between `BEGIN USER SECTION` and `END USER
SECTION`, then restore the two hand patches inside it: `#include "esp_attr.h"` and
`IRAM_ATTR` on `mydsp::compute`. Faust orders variables differently from run to run, so the
diff of that section is large even for small changes. If the whole file is regenerated,
also reapply the `looper_dsp.h` include, wrap `fDSP` after it is created, hand the `eg0`/`eg1`
zones to `setEnvZones`, allocate the looper before `fAudio->start`, restore the watchdog
pause in the audio task, and restore the hand-written `Wingie2` methods declared in `Wingie2.h`.

A successful build is required before flashing. On the Wingie2, verify startup,
bypass, two different loop lengths, automatic playback at the end of the buffer,
overdub, clear, mode changes, MIDI, and stability at high decay settings. Each release is
flashed and checked on hardware over USB serial before publishing; the MIDI
CCs for pan (10/42) and SOS (83) added in v4.30-duallooper.6 have not yet been tested
from a MIDI interface.
