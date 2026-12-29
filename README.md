# Anvil

An analogue-style percussion synthesizer with an eight-step sequencer for Akai MPC standalone hardware (an
instrument, VST2, built with the MPC Plugin SDK). Its panel follows the layout of a well-known semi-modular
percussion synthesizer (the Behringer Edge): two oscillators with a decay envelope, noise, a 4-pole filter, a VCA,
a pitch and velocity sequencer and a patch bay, plus an effect slot for each oscillator. The DSP, the drawings, the lettering and the emblem are original;
no maker's name or logo is on the panel.

![The panel](preview/01_panel.png)

## The sound

- **Two VCOs**: triangle or square. FREQUENCY covers ten octaves around C3. Each VCO's ENVELOPE (bipolar) sets how
  far the shared pitch envelope (EG DECAY) moves it: up for kicks and toms, down for rising slides. HARD SYNC
  restarts VCO 2 with VCO 1. 1-2 FM AMT lets VCO 1 modulate VCO 2's pitch.
- **Noise**: white or pink, or the EXT AUDIO jack's signal in its place.
- **The mixer** drives the filter when the levels are high (a tanh curve, anti-aliased).
- **The filter**: a 4-pole ladder, LP or HP (24 dB/octave), 20 Hz to 20 kHz. RESONANCE self-oscillates at the top.
  Its decay envelope has a bipolar ENVELOPE depth. NOISE/VCF MOD lets the noise (or the VCF MOD jack) move the
  cutoff.
- **The VCA**: a decay envelope with a FAST (1 ms) or SLOW (100 ms) attack, then VOLUME.
- **Velocity**: each step's VEL sets the height of all three envelopes, and shortens the filter's decay.
- **An effect for each VCO** (F5 EFFECTS, since 1.1): see below.

The voice runs at twice the sample rate. Its oscillators are band-limited: band-limited steps for the square's
edges and for sync, band-limited ramps for the triangle's corners. A 3.5 kHz square aliases at -79 dB and a
triangle at -107 dB. Each VCO drifts a few cents, slowly, as analogue ones do.

## The effects

Each VCO has its own effect slot, with the 38 effect types of Noema (same author): chorus, ensemble, flanger,
phaser, delays (on the tempo), ping-pong, tape echo, twelve reverbs (hall, plate, room, deep, gated, reverse...),
dimension, mood filter, pitch shifters, rotary, EQ, enhancer, compressor, distortions, amp, stereo width, auto pan
and noise gate. Each has a MIX and two parameters, whose values read in the type's units (a reverb's decay in
seconds, a delay's note value, a pitch in semitones...). PLACE sets where it sits:

- **PRE**: between the VCO and the mixer. The filter and the VCA shape the effect: a chorus, phaser, drive or
  pitch shifter on one oscillator, the other dry. A reverb or delay here is cut short by the VCA's decay.
- **POST** (the default): the VCO, through the VCA's envelope, is sent to the effect, and its return joins after
  the VCA at the VCO's LEVEL. Reverb and delay tails ring on past the hit. For the reverbs and delays, MIX is the
  return's level and the dry VCO stays in the filter; for the other types, MIX moves the VCO from the filter to the
  effect (as an insert's dry/wet blend does).

The effects are stereo. While a PRE effect is on, the mixer, the filter and the VCA run twice (left and right);
with the slots off, Anvil sounds exactly as 1.0 did. The tempo delays follow TEMPO on the INT clock, else the
MPC's tempo. The effects run at the voice's rate, twice the sample rate: two plates on PRE cost about 2 % of real
time on a desktop computer.

## The sequencer

Eight steps, each with a PITCH knob and a VEL knob. A step at velocity 0 is a rest: the previous hit decays on.
SEQ PITCH MOD sends the steps' pitches to both VCOs, to VCO 2 only, or nowhere.

| CLOCK | The steps run |
|---|---|
| MPC | with the MPC's transport and tempo, at SCALE (1/4 to 1/32T); step 1 falls on the bar |
| NOTE | one step per MIDI note: the MPC's sequencer plays the pattern |
| INT | at TEMPO (10 to 10,000 BPM: at the top the clock becomes a tone), with PLAY/STOP |

- **TRIGGER** plays the current step again; **ADVANCE** moves on a step and plays it. **PLAY/STOP** is lit while
  the sequencer runs; in MPC mode it gates the transport.
- **Notes (SETUP)**: *Play* hits at the note's pitch (C3 as set, the sequence follows the last note). *Steps* plays
  step 1 to 8 from C1 to G1 (or C3 to G3).
- **SETUP** also sets the PITCH knobs' reach (±5, ±2 or ±1 octave), quantizes them to semitones, sets the length
  (1 to 8 steps) and makes the VCOs restart at each hit (VCO RESET).

## The patch bay

Six cables connect the nine outputs to the fifteen inputs. Pick each cable's source, destination and amount on
the PATCH pages (F3, and F3 again for cables 4 to 6). On PANEL a cable's coloured plug shows in its two jacks.

- **Outputs**: OSC 1, OSC 2 (±5 V); OSC EG, VCF EG, VCA EG (0 to 8 V); TRIGGER (a 5 ms pulse); VELOCITY (0 to
  5 V); PITCH (±5 V); VCA (the audio).
- **Inputs**:
  - OSC 1 CV and OSC 2 CV: 1 V/octave.
  - OSC DECAY, VCF DECAY and VCA DECAY: 1 V moves a decay knob a tenth of its turn.
  - ADV/CLOCK: a rising edge is the next step (the clock stops).
  - TRIGGER: plays the current step.
  - VELOCITY: takes the step's place.
  - NOISE LEVEL, 1-2 FM AMT and VCA CV: added.
  - EXT AUDIO: replaces the noise.
  - TEMPO: 1 V/octave on the INT clock.
  - PLAY/STOP: a rising edge starts or stops.
  - VCF MOD: replaces the noise as the filter's modulation.
- **Feedback** works: a cable from an output back into the voice acts one sample later. The programs VELOCITY FM,
  TRILL HITS, DECAY STEPS, DRUM ROLLS, RAIN and DRUM KIT use the bay.

## Pages

| Key | Page | Q-Links (four at a time) |
|---|---|---|
| F1 | PANEL: the whole top face | the VCO 1 row, noise and output, the VCO 2 row, the filter |
| F2 | SEQUENCER: TEMPO, CLOCK, SCALE, the keys, the steps larger with their values | pitch 1-4, 5-8, velocity 1-4, 5-8 |
| F3 | PATCH 1-3, PATCH 4-6 (F3 again) | each cable's source, destination, amount |
| F4 | SETUP | notes, range, quantize, length; VCO reset, clock, scale, tempo |
| F5 | EFFECTS: VCO 1's and VCO 2's effect, side by side | VCO 1's type, mix, param 1, param 2; VCO 2's |

The program's name is in the bar over ANVIL on PANEL (touch it to choose one), and on SETUP.

## Programs

49 programs set the whole panel, the steps, the cables and the effects (not the clock or the note mode):
- **Drums**: ANVIL KICK, DEEP KICK, CLICK KICK, ZAP KICK, SNARE, CLOSED HAT, OPEN HAT, RIMSHOT, COWBELL, CONGAS,
  WOOD BLOCK, FM TOMS, ELECTRO TOMS, SHAKER, DRUM KIT (kick and snare from one patch), METAL HITS, HP CLANG.
- **Basses and sequences**: ACID STEPS, PLUCK BASS, RUBBER BASS, FM BASS, DARK PULSE, TECHNO STAB, SYNC SEQ, ARP
  BLIPS, MARIMBA, BELL TONES.
- **The patch bay**: VELOCITY FM, TRILL HITS, DECAY STEPS, DRUM ROLLS, RAIN.
- **Effects**: LASER, ROBOT TALK, NOISE SWEEPS, SWELL.
- **The effect slots** (1.1): PLATE SNARE, GATED KICK, AMP KICK, DUB RIM, ROOM TOMS, SPACE TOMS, TAPE COWBELL,
  OCTAVE METAL, CHORUS PLUCK, PHASER ACID, ROTARY PULSE, CRUSHED BLIPS.
- **INIT**.

The programs are levelled to about the same loudness.

## MIDI controllers

Anvil answers MIDI CC messages: the control moves on screen and in the sound, and the MPC's parameter display follows. A
switch takes its position from an equal part of 0 to 127. Where the MIDI specification has a standard number for the
job, Anvil uses it (7 volume, 71 resonance, 74 cutoff, 72 and 75 the VCF and VCA decays, 91 and 92 the two VCOs' effect mixes); the other controls sit on numbers it leaves undefined or general purpose.

| CC | Control | | CC | Control |
|---|---|---|---|---|
| 2 | Note Mode (switch) | | 80 | Scale (switch) |
| 3 | VCO1 Frequency | | 81 | Pitch 1 |
| 4 | Pitch Range (switch) | | 82 | Pitch 2 |
| 7 | Volume | | 83 | Pitch 3 |
| 8 | Quantize (switch) | | 85 | Pitch 4 |
| 9 | VCO1 Shape (switch) | | 86 | Pitch 5 |
| 10 | Length | | 87 | Pitch 6 |
| 12 | VCO Reset (switch) | | 89 | Pitch 7 |
| 14 | VCO1 Envelope | | 90 | Pitch 8 |
| 15 | Seq Pitch Mod (switch) | | 91 | VCO1 FX Mix |
| 16 | VCO1 Level | | 92 | VCO2 FX Mix |
| 17 | VCO EG Decay | | 102 | Vel 1 |
| 18 | VCO2 Frequency | | 103 | Vel 2 |
| 19 | VCO2 Shape (switch) | | 104 | Vel 3 |
| 20 | VCO2 Envelope | | 105 | Vel 4 |
| 21 | Hard Sync (switch) | | 106 | Vel 5 |
| 22 | VCO2 Level | | 107 | Vel 6 |
| 23 | 1-2 FM Amt | | 108 | Vel 7 |
| 24 | Noise Color (switch) | | 109 | Vel 8 |
| 25 | Noise/Ext | | 110 | Cable 1 Amount |
| 26 | VCA Mode (switch) | | 111 | Cable 2 Amount |
| 27 | VCF Mode (switch) | | 112 | Cable 3 Amount |
| 28 | VCF Envelope | | 113 | Cable 4 Amount |
| 29 | Noise/VCF Mod | | 114 | Cable 5 Amount |
| 30 | Tempo | | 115 | Cable 6 Amount |
| 31 | Clock (switch) | | 116 | VCO1 FX Param 1 |
| 71 | Resonance | | 117 | VCO1 FX Param 2 |
| 72 | VCF Decay | | 118 | VCO2 FX Param 1 |
| 74 | Cutoff | | 119 | VCO2 FX Param 2 |
| 75 | VCA Decay | | | |

Also: program change. Controls not in the table (the program, the patch bay's sources and destinations, the effects' types, the
sequencer's buttons) are for the MPC's own automation.

## Differences from the hardware

- One voice, mono unless an effect makes it stereo. No poly chain, MIDI channel switches or MIDI out.
- The effect slots are not on the hardware.
- The clock switch's MIDI and USB positions are MPC and NOTE here; the EXT AUDIO jack takes a patched output, not
  an outside signal.
- The patch bay has six cables, each with an amount (the hardware's cables have none).

## Building and testing

```
python3 tools/build.py      # the native build, the parameter check, the skin, the MPC builds, the validator
sh tests/run.sh             # every program, the clocks, the note modes, the voice, the patch bay, the effects, a project, 48 kHz
```

- `tools/make_skin.py` draws the pages.
- `tests/params.lock` keeps the parameters' numbers: new parameters go at the end.
- `build/tests/plugin_test build/native/anvil.so --levels > src/program_levels.h` levels the programs again after
  one changes.

## Changes

**1.2.0**
- MIDI CC control: 59 controllers move the panel's knobs and switches, with the standard numbers where the MIDI specification has one. The screen and the MPC's parameter display follow. See "MIDI controllers".
- A CC that arrives in the middle of an audio buffer takes effect at once, not at the next buffer.
- The parameters are unchanged (same numbers): projects saved with earlier versions load as they were.

Earlier versions: see the GitHub releases.

## Licence

GPL-3.0-only. Copyright (C) 2026 Stephane Schmitz.
