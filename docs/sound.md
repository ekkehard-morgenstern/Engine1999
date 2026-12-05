# Sound

Software synthesizer, split in two layers so the core can be tested without a sound device:

| File | Role |
|---|---|
| `mml.[ch]` | Parser of the `PLAY` music strings (no SDL): string → events with times in seconds. |
| `synth.[ch]` | The synthesizer core, no SDL: 16 channels (`SYNTH_NCHAN`: 1..8 music, 9..16 effects), oscillators (sine, square, triangle, noise), mixer, a time-ordered event queue and the per-channel time cursors. All times are nanosecond time stamps passed in by the caller; it has no clock and no locking. Tested by `synthtest1`. |
| `sdlaudio.[ch]` | The host side: opens the SDL audio device (mono, float, 44100 Hz, 1024-sample buffers), runs a worker thread that applies the queued events when their time has come (looks at the queue at least every millisecond, using `sdlutil_getnsec/nanosleep`), and the audio callback that renders the synth. One mutex guards the synth. The `sdlaud_*` calls do nothing (`sdlaud_busy()` is false) if no audio device could be opened (`sdl_init()` then prints a warning and runs without sound). |

## API (`sdlaudio.h`)

`sdlaud_playnote( chan, note, vol, beats )`, `sdlaud_playfreq( chan, freq, vol, beats )`, `sdlaud_stopchan( chan, beats )`,
`sdlaud_setwave( chan, wave )`, `sdlaud_setbpm( bpm )` / `sdlaud_getbpm()`, `sdlaud_syncchans( mask )`, `sdlaud_silencechan( chan )`,
`sdlaud_silenceall()`, `sdlaud_busy( chan )` (the channel sounds, fades, has events queued or a sequence still running).

- **Notes** 0..71 (0 = 110 Hz = A2, 12 per octave, up to ~6.6 kHz); **frequencies** 20..20000 Hz; **volume** 0..1; invalid arguments are ignored.
- **Time.** Every channel has a *cursor*: the time its next event is due. Each call takes the event's start time from the cursor and moves the cursor on by `beats` (1 beat = 60/bpm s; default 60 bpm = 1 s). So a melody is queued by simply calling `sdlaud_playnote()` once per note with its length; the calls return at once and the worker plays them at the right times. A rest is `sdlaud_stopchan( chan, beats )`. A cursor that has fallen behind the clock (the sequence has run out) restarts at the current time. `sdlaud_syncchans( mask )` moves the cursors of the channels in the mask to the latest of them, so a chord (or several voices) can be started together: sync, then queue the voices.
- **Order.** The queue is sorted by time (equal times keep the order queued), so a channel with events far ahead does not hold up the others.
- **Wave types**: `SYNTH_SINE`, `SYNTH_SQUARE`, `SYNTH_TRIANGLE`, `SYNTH_NOISE` (sample-and-hold white noise that changes at the channel's frequency). `sdlaud_setwave()` is a queued event too (no duration). Square and noise are scaled to ±0.5 so that all waves are of similar loudness at the same volume; square/triangle are naive (not band-limited), so high notes alias a bit.
- **No clicks**: volume changes are slewed over 2.5 ms; a pitch change on a sounding note keeps the phase; a new note starts at phase 0. The mixer sums the channels and scales the sum down when the channel volumes add up to more than 1 (no clipping).
- **Precision.** Event times are exact to the worker's wake-up (≈1 ms), not sample-exact; the pitch is exact (phase accumulator).

## BASIC statements (implemented)

Channels are numbered 1..16 in BASIC (0..15 in the host): **1..8 are the music channels** (`PLAY` voice n plays on channel n; `SOUND`, `WAVE`, ... as you like) and **9..16 the effects channels**, which `SFX` without a channel uses (the highest free one, 16 down to 9; a music channel is never taken; with all eight busy it takes channel 16 and the effect waits behind what that channel has queued). Any statement may use any channel 1..16, `SFX n, ch` too (the split is a convention, not a restriction; before 2026-11-07 there were 8 channels and `SFX` took the highest free one of them, which could hijack a music channel). Programs that use only channels 1..8 are not affected. Everything is queued and returns at once; nothing blocks until the music is over.

```
TEMPO bpm                        tempo of the beats of SOUND, 1..1000, default 60 (1 beat = 1 s)
WAVE ch, w                       wave type: 0 sine, 1 square, 2 triangle, 3 noise, or the instrument 4..63 (see "Instruments"); applies to the sounds queued after it
SOUND ch, freq, beats [, vol [, f2]]  a tone of freq Hz (20..20000) for "beats", volume 0..1 (default 0.5), gliding to f2 (see effects).
                                 freq 0 = a rest of "beats". The tone ends after its beats (like a note of sheet music; a rest adds silence on top).
                                 beats -1 = no end: the tone goes on until the next SOUND on the
                                 channel (or SOUND OFF); beats 0 = a note of zero length: nothing sounds, but the
                                 statement's state changes happen (an earlier held tone ends); SOUND on a channel always follows what the channel has queued
SOUND OFF [ch]                   silences the channel (no channel or 0 = all) now and forgets what is queued for it
SOUND SYNC ch [, ch ...]         lines up the time of the channels, so that what is queued next starts together on all of them
PLAY a$ [, b$ ...]               music strings, up to 8; string n plays on channel n, all voices start together (PLAY syncs
                                 the voices' channels first, so they start after what these channels still have queued)
PLAYING( ch )                    -1 while the channel sounds or has something queued (also a rest that is still to come), else 0
```

A wrong argument is "Illegal argument". `PLAY` parses all its strings before it queues anything: a mistake is reported (`? Unknown
music command 'X' in line 20`) and nothing plays. Without an audio device (or in `repltest1`, which has no sound output) the
statements check their arguments and do nothing, and `PLAYING` is 0. `WAVE` is an event at the channel's current time (it takes
no time itself), so `WAVE 1,1: SOUND 1,440,1` and `SOUND 1,440,1: WAVE 1,1: SOUND 1,880,1` do what they say: in the second the
first note is a sine and the second one a square.

Music strings (`mml.[ch]`, case-insensitive, blanks and `;` are ignored):

```
A..G [#|+|-] [n] [.]   a note (# or + sharp, - flat), n = length: 1 whole, 2 half, 4 quarter ... 64; each dot adds half of what
                       is before; without n the default length (L) applies
R or P [n] [.]         a rest
O n    octave 0..8 (O4: middle C = C4, A4 = 440 Hz); <  >   one octave down / up
L n    default length 1..64 (4)      T n   quarter notes per minute 1..1000 (120)
V x    volume 0..1 with decimals (0.5)      W n  or  I n   wave 0..3, or the instrument 4..63 (the channel keeps its wave / instrument otherwise)
ML MN MS   the note fills its length / sounds 7/8 of it (default) / 3/4 of it; the rest is silence, so equal notes in a row are heard separately
[CEG]n     a chord (2.. 16 notes: A..G with # + -, and < > for the octave): the notes start together and last for the length n (dots too); an instrument with
           POLY gives each note a voice (see "Polyphony"), a single-voice instrument plays only the last one
K m[,s]    the filter cutoff of an instrument: m times the note frequency (0.01..64), reached within s seconds (0..60, default at once); KR[,s]: the instrument's own again
```

Example: `PLAY "T120 O4 L8 CDEF G4 G4", "T120 O2 L2 C G"` (melody and bass line), `PLAY "W3 V1 ML O1 C16"` (a drum-like noise burst).
The duration in a music string is in seconds (from its `T`), converted to the host's beats with the tempo of `TEMPO`, so `TEMPO`
doesn't change how fast a `PLAY` string plays. Notes below 20 Hz (octave 0 C..) are errors. A string may have 100000 events at most.
Chords: use one string per note (`PLAY "C","E","G"`), voices of one `PLAY` start together. The commands for sound effects (`H`, `S`, `X`, `~`, `^`) are described below.

Instructions: `SND` (parameter = `SNDK_*`: 1 SOUND, 2 PLAY, 3 WAVE, 4 TEMPO, 5 OFF, 6 SYNC, 7..13 effects) and `PLNG`; see `instset.h`. The VM calls the
host through `vm_sound_t` (`vm.h`: tone, setwave, setbpm, getbpm, sync, silence, busy), `repl_t.sound` hands it to the VM,
`engine1999.c` maps it to `sdlaud_*`. Tests: `vmtest1` (sound output that logs the calls), `repltest1` (no sound output),
`synthtest1` (`mml`, queue, busy), `asmtest1` (encodings, round trip).

## Cost of many short notes

Every `SOUND` / note of a `PLAY` string becomes one queued event (one allocation, a lock, an insertion at the end of the
time-ordered queue). Measured with `SDL_AUDIODRIVER=dummy`: 3000 notes of 1.2 ms (a "high BPM effect") cost 0.001 s CPU to queue and
about 0.1 s CPU for the 3.6 s they play (the audio callback itself is most of it); an idle audio engine costs <0.5 % of a core
(the worker sleeps on a condition variable while the queue is empty). Queueing in time order is O(1) (queue tail); the
queue holds 262144 events. So thousands of events per second are fine for the host, but a BASIC program that issues `SOUND` from a
loop per step pays the VM cost per call, and a rapid pitch sweep made of notes is a clumsy way to describe a smooth effect.
Hence the proposal below: describe effects by a few parameters and let the synth do the per-sample work.

## Sound effects (implemented)

Effects like laser shots, explosions, engine hum or power-ups are continuous changes (glide, wobble, fade), not note sequences. They cost
one statement (one event), and the synth does the per-sample work (`synth_render()`), so a smooth effect doesn't need thousands of notes.

```
PITCH ch, freq                 at once (no queue): the pitch of the channel (20..20000 Hz); stops a glide
VOLUME ch, vol                 at once: the volume of the channel's note (0..1; 0 = silent, but the note goes on and can be raised again)
SOUND ch, f1, beats, vol, f2   the pitch glides from f1 to f2 (exponentially: evenly in musical terms) during the tone; f2 20..20000, beats > 0
ENVELOPE ch, a, d, s, r        attack, decay (seconds 0..60), sustain level 0..1, release (seconds) for the tones that follow; ENVELOPE ch = default
VIBRATO ch, rate, depth        pitch LFO: rate 0..100 Hz, depth 0..24 semitones (0 = off)
TREMOLO ch, rate, depth        volume LFO: rate 0..100 Hz, depth 0..1 (0 = off)
SFX n, a$                      stores the music string a$ as effect n (1..64); it is parsed at once (a mistake is an error now)
SFX n [, ch]                   plays effect n on channel ch; without ch on a free effects channel (the highest of 9..16 that isn't busy, else 16)
```

- `PITCH`/`VOLUME` take effect immediately: no allocation, no queue (a lock and a few stores), so calling them every frame (60 per second,
  for instance from an `EVERY` timer once there is one) is cheap. Typical use: `SOUND 1,100,0` starts a tone without an end, then the
  game loop does `PITCH 1,100+speed*3` (and `WAIT 1` for a frame without busy-waiting; see `demos/sfx.bas`). `VOLUME` changes the volume of the sounding note (smoothly, no click).
- `ENVELOPE`, `VIBRATO`, `TREMOLO`, `WAVE` and the glide are events on the channel's time line, so they apply at the right place in a
  sequence. They stay in effect until changed. Without an `ENVELOPE` a note fades in and out within 2.5 ms (no click); with one the
  note rises in `a` seconds, falls to the sustain level in `d` seconds and holds it until its end, then falls to silence in `r` seconds
  (the channel counts as busy during the release; a new note during the release goes up from where the level is; times of 0 are instant).
- **`CUTOFF ch, mult [, seconds]`** (roadmap item 87, token 76) is the statement form of `K`: the filter cutoff of the instrument on the channel glides (geometrically: the same number of octaves a second) to `mult` x the note frequency within `seconds` (default 0 = at once); `mult` -1 = the instrument's own cutoff again (the glide goes there and the override ends). It is an event on the channel's time line like `VIBRATO`, so a sweep in the middle of a `PLAY` sequence is `PLAY "I20 K1 C K30,2 D"`. An instrument without a filter is wide open (64 x the note) until a `CUTOFF` gives it one; selecting another instrument drops the setting; `SFX` gives it back like the other settings. Values: `mult` -1 or 0.01..64, `seconds` 0..60, else "Illegal argument". Host: `vm_sound_t.setcut`, `sdlaud_setcutoff`, `SYNTH_EV_CUT`; instruction `SND` kind 16.
- **Stereo and `PAN ch, pos`** (roadmap item 88, token 77): the output is **stereo** since 2026-11-11 (`synth_render_stereo()`; the SDL device is opened with two channels; `synth_render()` is still the mono mix, for tests and tools). `PAN` puts a channel at `pos` = -1 (left) .. 0 (centre) .. 1 (right); it is queued on the channel's time line like `CUTOFF`, so it applies at the right place in a sequence, and in a `PLAY` string `Y pos` does the same (`Y-1 C Y0 E Y1 G`). The law is a **balance**: the far side falls linearly (at `pos` 0.5 the left side has half the level) and the near side keeps its level, so a centred channel sounds exactly as in mono (bit for bit: the old levels and calibrations are untouched) and a hard-panned one is full on one side only (the loudness mix normalization of loud chords is applied to both sides). The voices of a polyphonic (`POLY`) channel follow the channel's position, also notes that already sound. `SFX` plays an effect in the centre (it resets the position like the other channel settings) and gives the program's position back when the effect is over. The sound log shows `pan p`. C API: `SYNTH_EV_PAN` (`synth_chan_t.pan`), `sdlaud_setpan()`, `vm_sound_t.setpan` (a new last field, may be 0), `vm_chanstate_t.pan`, `SND` kind 17, `MML_PAN`. The console host has no sound output: it only checks the arguments. A hosttest (real window host, SDL "disk" driver, stereo recording) checks that a note at `Y-1` is only in the left channel and the next one at `Y1` only in the right.
- **FM feedback and the second algorithm** (roadmap item 88): `OSC ... FB index` makes an oscillator modulate its own phase with its last output (the output before the oscillator's level; index 0..8 radians, falls with `FMDECAY` like the FM index): a sine of level 0.5 at 500 Hz measures 0.26 / 0.13 / 0.11 / 0.05 for the first four harmonics with `FB 2` and 0.49 / 0.07 / 0.016 / 0.004 with `FB 0.3` (a plain sine: only the first); `FB 8` is rough (the self-modulation turns chaotic, the harmonics are smeared into a noisy tone) but stays within the level. `ALGO 1` lets the LAST oscillator modulate all the other ones (each with its own `FM` index) instead of only the one before it: one modulator, two carriers (`OSC SINE 0.25 1 0 0.5 FM 2; OSC SINE 0.25 3 0 0.5 FM 2; OSC SINE 1 0.5 MOD; ALGO 1` has the sidebands of both carriers at 500 Hz distance; in the chain only the last carrier is modulated). The presets do not use them (bit-identical). The instrument editor has a **Feedback** slider (for the oscillator chosen on the Osc pages) and an **Algorithm 1** check on its FM tab.
- **Music string commands** for effects (`mml.[ch]`): `H f[,n]` (a tone of f Hz, for noise), `S f1,f2[,n]` (sweep), `X a,d,s,r` / `XR`
  (envelope / default), `~ rate,depth` (vibrato), `^ rate,depth` (tremolo), `Y pos` (stereo position -1 .. 1). Numbers may have decimals, values are separated by
  commas. So a laser is `SFX 1,"W1 ML S3000,200,8"`, an explosion `SFX 2,"W3 ML X0,0.02,0.4,0.5 S800,60,2"`, a power-up
  `SFX 3,"W2 ML ~8,0.4 S300,1200,4"`.
- **`SFX n, ch`** starts from a clean channel: it first resets wave (sine), envelope, vibrato and tremolo of the channel; the
  when the effect is over (after the release of its envelope) it gives the channel back as the program had set it before the effect (the wave, envelope, vibrato and tremolo of an earlier `WAVE`, `ENVELOPE`, `VIBRATO`, `TREMOLO` or of the `W` `X` `~` `^` commands of a `PLAY`; the defaults if it had set none), so a following `SOUND` on that channel sounds as before; the channel counts as busy until then. (`PLAY` leaves its settings, like `WAVE`.) The VM keeps what it set on each channel (`vm_t.chanstate`) and restores only what the effect changed; before 2026-11-07 the effect reset the channel to the defaults, which silenced `orchard2`'s march (a low sine instead of the square wave a `PLAY` had left on the channel). An `SFX` without a channel takes the highest free channel, so this matters when all higher ones are busy. Effects are stored in
  the VM: they stay across direct mode lines, but `RUN`, `NEW` and `LOAD` clear them (define them at the start of the program).
  The host receives the events like those of `PLAY`; the event count is small because sweeps and envelopes are single events.
- Wrong arguments are "Illegal argument", an `SFX` that was never defined is "Undefined effect".

Host interface: `vm_sound_t` has `tone( chan, freq, freq2, vol, beats )` (freq2 != 0: glide), `setenv`, `setvib`, `settrem`, `setpitch`,
`setvolume`, `setinst`, `setcut`, `chord`; `sdlaud_playsweep`, `sdlaud_setenvelope/setvibrato/settremolo` (queued) and `sdlaud_setpitch/setvolume` (at once);
`synth_schedule_ev()` with `synth_evspec_t`, `synth_setpitch/setvolume`. Instructions: `SND` kinds 7..13 (see `instset.h`).

Not done: stereo, `SFX` with parameters (a filter, a pulse width and a pitch envelope exist now as parts of the instruments in `synth.[ch]`, see "Instruments", but have no statements yet).

## Sound log (debugging)

`ENGINE1999_SOUNDLOG=file engine1999 ...` (or `-` for standard error) writes a text log of the sound output of the window host, off by default: one line for every call the VM makes to the host (`tone freq f freq2 f2 vol v beats b` where beats -1 = held and 0 = a note of zero length, `wave`, `envelope`, `vibrato`, `tremolo`, `pitch`, `volume`, `tempo`, `sync mask`, `silence`), each with the time in seconds since the first sound call and the channel (`ch1`..`ch8`, `all`), and twice a second a `state` line: tempo, length of the event queue and for each channel `on` / `off`, the gain, and `+s` (how many seconds ahead of now the channel is queued) or `idle`, and `pkX`: the loudest sample the channel actually *rendered* since the last state line (so `pk0.00` on a channel that is asked for tones = nothing audible came out), then for the mix `mix pkX`, the number of calls of the audio device's callback since the last line, their size in frames (before 2026-11-15: in floats, twice the frames), and the longest pause between two calls; the first line of the log names the audio driver and the buffer size the device granted. (The state lines come every 0.5 s: a sound that repeats every 0.25 s is always seen in the same phase, so look at `pk`, not at `on` / `off`.) The state lines are written by the audio worker (`sdlaud_setlog()`). Use it to see whether a missing sound is never asked for (no `tone` line), asked for but not played (state of the channel), or queued far ahead. With `SDL_AUDIODRIVER=disk` (`SDL_DISKAUDIOFILE=out.raw`, 32-bit float mono, 44100 Hz) the sound can also be recorded without a sound card. Not available in the console host (it has no sound).

## Instruments (roadmap item 81; core 2026-11-10, language the same day)

`synth.[ch]` has instruments: instruments 0..3 are the four basic waves (the original signal path, unchanged sample for sample),
instruments 4..63 are *subtractive / layered* voices. An instrument (`synth_inst_t`) has:

| Part | Fields |
|---|---|
| 1..3 oscillators | wave (sine, square, triangle, noise, **saw**), level 0..2, frequency ratio to the note (noise: 0 = white noise at the sample rate), detune in cents, pulse width 0.02..0.98 for the square; **a negative ratio is a fixed frequency** of -ratio Hz (1..20000: the oscillator ignores the note, the pitch envelope and the vibrato; for noise it is the rate of the sample-and-hold) and the flag **`POST`** lets the oscillator bypass the filter (it is mixed in behind it). Square, pulse and saw are **band-limited** (polyBLEP), so high notes do not alias much. |
| low-pass filter | cutoff = note frequency x `cutmul` (follows the note and its glide / vibrato; 0 = no filter), resonance 0..0.95, a filter envelope (`fenv` octaves above the cutoff at the note start, decaying with the time constant `fdecay`). A state variable filter in TPT form: stable at every setting (the first version, Chamberlin, blew up at high cutoff with damping: found by the `PLUCK` preset). The coefficients are recomputed every 32 samples. |
| pitch envelope | `pitch` semitones off at the note start, decaying with the time constant `pitchtime` (kick, tom, zap). |
| default ADSR | used while the program has set no `ENVELOPE` on the channel; an `ENVELOPE` wins, `ENVELOPE ch` (default) gives the instrument's back. |
| default vibrato | used while the program has set no `VIBRATO` (depth 0) on the channel. |
| gain | the drive into a soft limiter (0..4): the signal is untouched up to 0.8 and compressed smoothly towards 1.0 above it, so the instrument's output never exceeds the volume asked for (a plain gain-1 sine peaks at about 95 % of it) and a high gain makes the instrument louder on average without clipping. |

**Selecting** (BASIC): `WAVE ch, n` with n = 0..31 (0..3 the basic waves, 4..63 instruments), `W n` or `I n` in a `PLAY` string. It is an event on
the channel's time line like `WAVE` always was, so it applies at the right place in a sequence; `vm_chanstate_t` keeps it and `SFX` gives it back.
**Defining**: `INSTRUMENT n, a$` (n = 4..63; 0..3 are fixed: "Illegal argument") parses the definition string at once (a mistake is an error now) and hands the instrument to the host;
`INSTRUMENT n` puts the factory instrument back (4..31 a preset, 32..63 a plain sine named `USER`).

**Redefining is queued, like `PLAY` (2026-11-10, owner's design).** The VM keeps the program's definitions. Every time a channel selects an instrument 4..63 (`WAVE`, `W` / `I` in `PLAY`)
it gets a **snapshot** of the definition as it is *at that moment of the program*, queued on the channel's time line, and the channel plays with its own copy (`SYNTH_EV_INSTDEF`).
`INSTRUMENT n, def$` stores the new definition and then queues a fresh snapshot, at each channel's own cursor, on every channel that currently uses instrument n. So notes
queued *before* the statement keep the old sound and notes queued *after* it use the new one, however far ahead the music has been queued and whatever the other channels have queued:

```
PLAY "I20 O2 L8 CDEF GAB>C"           ' plays with the instrument as it is now
INSTRUMENT 20, "OSC SQUARE 0.5 1 0 0.2; FILTER 2"
PLAY "I20 O2 L8 CDEF GAB>C"           ' starts after the first one and uses the new definition (a PLAY without I20 does too: channel 1 still uses 20)
```
Channels that use another number are not touched. A change comes at a note boundary, so a note that sounds does not change under you. A program's instruments are put back to
factory when the program run ends or is replaced (`RUN`, `NEW`, `LOAD`; `CHAIN` keeps them like the `SFX` definitions); channels keep the snapshots they hold until they select something else.
Without a sound output the statement only checks its arguments.
(C side: the synth's own table `synth_setinst()` is only the default of `SYNTH_EV_INST` / `SYNTH_EV_WAVE` with a number; the VM uses `SYNTH_EV_INSTDEF` through
`vm_sound_t.setinst( chan, n, def )` and `sdlaud_setinst( chan, n, def )`.)

Definition string (`mml_parse_inst()`, `mml.h`): commands separated by `;`, values by blanks or commas, case does not matter. It starts from a plain sine instrument:

```
NAME w                                 up to 11 letters / digits / _
OSC wave [level [ratio [cents [pw]]]] [FM index] [MOD] [POST]
                                       up to 3; wave = SINE SQUARE TRIANGLE NOISE SAW (or 0..4); level 0..2 (1), ratio 0..64 (1; noise 0 = white noise;
                                       NEGATIVE = a fixed frequency of -ratio Hz, 1..20000, independent of the note), cents -2400..2400 (0), pulse width
                                       of SQUARE 0.02..0.98 (0.5); POST = the oscillator bypasses the filter (mixed in behind it);
                                       FM index (0..20 radians) = the NEXT oscillator modulates the phase of this one; FB index (0..8 radians) = the oscillator
                                       modulates ITSELF with its last output (feedback); MOD = a modulator only (not mixed)
FILTER cutmul [res [fenv [fdecay]]]    low-pass at note frequency * cutmul (0..64); resonance 0..0.95; fenv -6..6 octaves; fdecay 0..10 s (0.2)
PITCH semitones seconds                pitch envelope (-48..48, 0..10)
ENV a d s r                            default envelope (seconds 0..60, sustain 0..1)
VIB rate depth                         default vibrato (0..100 Hz, 0..24 semitones)
FMDECAY seconds                        the FM and feedback indexes fall exponentially with this time constant (0..10; 0 = they stay)
ALGO 0|1                               FM algorithm: 0 = chain (each oscillator is modulated by the next, the default), 1 = the LAST oscillator modulates all the others
POLY n                                 voices 1..8 (1): see "Polyphony"
GAIN g                                 overall level 0..4 (1)
```
Example: `INSTRUMENT 20, "NAME MYBASS; OSC SAW 0.8; OSC SQUARE 0.6 0.5 0 0.3; FILTER 3 0.3 2 0.15; ENV 0.005 0.2 0.6 0.1; GAIN 0.6"`, then `PLAY "I20 O2 L8 CDEF"`.
Errors: "Unknown instrument command 'X'", "Wave name expected after OSC ...", "POST, MOD, FM or FB expected after the OSC values", "A number is missing after FM (or FB)", "At most 3 oscillators", "Wrong number of values in the instrument definition",
"Instrument value out of range".

A new note (a channel that was not sounding, or one in its release) restarts the pitch and filter envelopes; a legato note (a `PLAY` on a sounding channel without an
envelope release in between) only changes the pitch. C API: `synth_setinst( s, n, def )` (4..31, every field range checked), `synth_getinst`,
`synth_instname`, `synth_instdefault`, `synth_instpreset`; the instruments live in `synth_t`, so every synth starts with the presets.

**Presets** (a first draft: names and sounds are to be agreed with the owner, he has not heard them): 4 BASS, 5 LEAD, 6 PAD, 7 PLUCK, 8 ORGAN,
9 STRINGS, 10 BRASS, 11 FLUTE, 12 BELL, 13 KICK, 14 SNARE, 15 HIHAT, 16 TOM, 17 CLAP, 18 ZAP, 19 EPIANO 20 ACOUSTIC, 21 METAL, 22 DISTGUIT, 23 METALLOPHONE, 24 MARIMBA, 25 HARP, 26 CLARINET, 27 ACIDBASS, 28..31 UNASSIGNED (a plain sine; placeholders for later presets) (32..63 are free for the user's own instruments;
they start as a plain sine named `USER`). **Second set 2026-11-11 (not heard by me):** ACOUSTIC steel-string guitar (saw + octave, falling filter, `POLY 6`), METAL palm-muted rhythm guitar (FM saw on saw, `POLY 3` for power chords), DISTGUIT sustained distortion lead (FM index 3, vibrato, `POLY 2`), METALLOPHONE (FM bar, `POLY 6`), MARIMBA (FM with a 4 x modulator whose index dies in 60 ms, `POLY 6`), HARP (`POLY 8`), CLARINET (square + triangle, filter, vibrato), ACIDBASS (resonant saw, filter envelope). Distortion is made with FM (the gain is only the drive of a soft limiter, and every preset is calibrated to RMS 0.34). The names may be 15 characters long now. **Revised 2026-11-11 with FM and polyphony (not heard by me):** BELL is an FM bell (carrier 1 modulated by a 3.5 x sine, index 4 falling with `FMDECAY 0.8`, plus the 5.4 x partial), EPIANO an FM electric piano (1:1, index 2 falling in 0.5 s, plus a quiet 14 x tine), BRASS an FM brass (index 3 falling in 0.6 s, a detuned saw added); PAD, ORGAN, STRINGS, BELL and EPIANO are `POLY 4`, PLUCK `POLY 3` (chords with `[CEG]`, notes ring out under the next one). Gains recalibrated (BRASS 1.24, BELL 1.89, EPIANO 2.14). BASS, LEAD, FLUTE and the percussion are unchanged and stay one voice. The percussion presets want a note of about 55 to 220 Hz (`O1 A` .. `O3 A`); their pitch envelopes are relative.

**The instrument editor (2026-11-10, roadmap item 85):** `tools/insted.bas` (`TOOL "insted"`) is a UI program in the style of `sfxed` that builds the definition string from sliders and plays it: tabs for the three oscillators (wave, level, ratio or **Fixed** Hz, cents, pulse width, **Post**, On), the filter and pitch envelope, and the envelope, vibrato and gain; `<` / `>` step through the factory instruments, `New` starts from a plain sine; **Play**, **Chord** (root, major third, fifth on channels 1 to 3), **Hold** (the note sounds until Stop and every change is heard at once: the instrument is redefined while it sounds, and the Note slider bends the pitch with `PITCH`), play on change; the string can be edited and applied with Return; Save / Open (`.ins`: one line), Export (`INSTRUMENT n,"..."` as a BASIC line), Copy (clipboard). It uses instrument 31. Details and the tests: `docs/ui-subsystem.md`, `docs/build-and-test.md` (`instedtest.sh`, `synthtest1`).

**The tracker (2026-11-11, roadmap item 56):** `tools/tracker.bas` (`TOOL "tracker"`, 1000 lines of BASIC, **not heard by me**) is a pattern based editor in the style of the Amiga trackers on the new character grid widget (`UI GRID`, `docs/ui-subsystem.md`). **Song:** up to 32 patterns (16 / 32 / 48 / 64 rows; a row is a sixteenth note, so `BPM` beats a minute make 4 rows a beat) in an order of up to 64 slots, 8 channels (= the music channels 1..8, so `PLAY` of 8 voices); a cell is a note (tracker note n = 12 * octave + semitone + 1, C-4 = 49 = middle C = `O4 C`; E-0 .. B-7 are playable, `===` is a note off), an instrument 4..63 (0 = the one before) and a volume 0..F (none = the one before; V = x / 15, no volume = 0.8); per channel a start instrument (`Ch = Ins`), a pan (-100..100, `Y` in the string) and Mute. **Playing** (rewritten 2026-11-11 so that the song can be changed while it plays) makes the `PLAY` strings in pieces, about 8 rows ahead of the playhead, and hands each piece to its voice through the `play:` driver (`OPEN "play:n"`, one voice each: a piece goes onto the end of that channel's queue without syncing the others). A piece starts at an event (a note or note off) and ends at the next one, so a long note or rest is queued as a whole; every piece restates tempo and volume (the parser starts each string with its defaults). The song is read from the patterns when a piece is made, so a change of a cell that lies *behind* what is queued is simply heard when the playhead gets there; one that lies *inside* what the channel has queued (a note inside a held one, a cleared note that ended a piece) makes the tracker queue that channel anew at the next row (`SOUND OFF ch`, a note that still sounds is carried on, instrument and volume as they were before: it is struck again, a small glitch on that channel only). Mute is `SOUND OFF ch` at once (unmuting queues the channel anew), Pan / start instrument likewise per channel; the tempo and changes of the order or of a pattern length queue all channels anew (all notes that still sound are struck again). A song that fell behind (a dialog blocked the program) is queued anew from where the playhead is. The playhead follows in the grid from the clock (`TI`, so it is only as exact as the 60 Hz timer); the check **Follow** lets the cursor run with it, without it the cursor can be anywhere (edit ahead of the playhead). **Colors:** note blue (sharps purple), note off red, instrument green, volume orange, empty fields and muted channels grey, a tinted row every 4th / 16th row, the playing row yellow, the cursor field inverted (the palette entries 240..255 of the UI layer are set while the tracker runs and put back). A row is a sixteenth: a note that lasts k rows is made from the pieces 16, 12, 8, 6, 4, 3, 2, 1 rows (`1 2. 2 4. 4 8. 8 16`), the pieces of one note are joined with `ML` (full legato: the instrument is not retriggered) and its last piece is played with `MN` (the normal 1/8 gap, so the next note starts again; the release of instruments with a long release overlaps the next note only on a `POLY` instrument); rests are `R` pieces; instrument and volume are only written when they change. **Loops (2026-11-11):** the radio buttons **Once** / **Loop pat** / **Loop song** (editing row) say what happens at the end: Once stops (the notes ring out no further), Loop pat repeats the pattern of the slot that plays when the play starts or the mode is changed, Loop song goes back to the first slot. The queue counts *virtual* rows (the flat rows of the song, and after the end of the loop the rows of its start again; `FV`), so a loop is queued ahead of the playhead like the rest, without a gap; a note that is held to the end of the loop is cut there (a round starts as if from silence, the instrument and volume of the last notes stay); an edit is checked against every round that is queued (`TOUCH`). Changing the mode while playing queues everything anew at the next row. **Layout (2026-11-11):** the transport (Song / Pattern / Here / Stop, tempo), the editing row (octave, instrument, Step, Follow, Quit) and the grid (13 rows) are always there; under the grid a `UI TAB` strip chooses a pane: **Order** (slots, patterns, length), **Channel** (Mute, Pan, `Ch = Ins`) or **File** (Save / Open / Export / Copy / Clear), so more controls fit without new rows. **Editing:** the keys of a piano (`Z S X D C V G B H N J M`, `Q 2 W 3 E R 5 T 6 Y 7 U I` an octave higher) write the note with the current instrument and step down; the instrument is two digits, the volume a hex digit; Enter plays the row, Space plays from the cursor / stops; `[ ]` choose the instrument, `- +` the octave; **Export** writes the song as BASIC lines (`INSTRUMENT` lines for the instruments 32..63 that it uses, `V1$=` .. `V8$=` in pieces of at most 150 characters, `PLAY V1$,...,V8$`), **Copy** puts them on the clipboard, **Save / Open** use a text file (`.trk`: `TRACKER 1`, `BPM`, `CHANNEL`, `ORDER`, `INSTRUMENT n definition`, `PATTERN p rows` and one `C row channel note instrument volume` line per used cell; `demos/groove.trk` is an example). **Tests:** `trackertest.sh` (in `make check`): `TRACKER_HEADLESS=1 engine1999c tools/tracker.bas` runs 36 checks of the string code (also loops, the pieces, the carrying on of a held note and which edits queue a channel anew) (note names, piano keys, the exact `PLAY` strings of channels with held notes, note offs, rests, instruments, volumes, pan, a start from a later row, a second slot, the editing keys, save + open, the exported lines; `PLAY` itself checks the strings) and opens `demos/groove.trk`; seen in the window host under Xvfb (notes typed with XTest, playhead, the demo song played: stereo recording at RMS 0.08 .. 0.15 per side, peak <= 0.83). Not done: copy / paste of rows, a selection, transpose, per-row effects (arpeggio, slide, volume slide: `PITCH` / `VOLUME` events would do them), a score view, a loop, tempo changes inside a song, patterns longer than 64 rows, undo.

**Loudness of the presets (2026-11-10):** the gains of the 16 presets are calibrated so that a one-second note at volume 1 (A3; A1 for KICK and TOM) has an RMS of about **0.34** in every preset (a basic sine has 0.71, a triangle 0.58, a square 0.5) and a peak below 1.0: the volume `V` of a `PLAY` string means about the same for every instrument, and an instrument's `V` can be chosen like a wave's. `synthtest1` checks it (RMS 0.30 .. 0.38, peak <= 1). The calibration was done by measuring (an offline renderer replaying a music string like the VM and the host do; it was a scratchpad tool); redo it after changing a preset's sound (the gain is the first number on the second line of its row in `synth_presets`).

**Fixed-frequency oscillators and `POST` (2026-11-10, owner's request after listening to FLUTE):** the first FLUTE had its breath noise tied to the note (a noise oscillator at 8 x the note, then the key-following filter at 4 x the note), so its breath was a low rumble in low octaves (measured: the noise centred at about 190 Hz at A2, 800 Hz at A4, 3 kHz at A6) and only sounded like breath above octave 4. Now the breath is `OSC NOISE 0.08 -5000 POST`: a sample-and-hold noise at a fixed 5000 Hz, behind the filter, so it is the same at every note (measured: identical level and 2500 sign changes per second at A2 and A6). The same two features suit a pitch-independent hiss (a hi-hat), a chiff, or a fixed formant. A noise oscillator with ratio 0 is still white noise (a new value every sample).

Cost (`synthtest1`, one core, optimized build): 16 channels with the three-oscillator presets + filter = **about 5 % of a core**.
Tests: `synthtest1` (369 checks): table / names, every preset (finite, audible, peak <= 1, silent after its release), ratio and cents (pitch measured), saw alias level and
amplitude, pulse width harmonics, low-pass attenuation measured with a Goertzel filter, resonance at the limits, pitch envelope, envelope
precedence, `WAVE` after an instrument identical to the plain wave, validation; also under ASan / UBSan. `vmtest1` (definitions and errors, `WAVE` 4..63, `I` / `W` in `PLAY`, the `SFX` give-back, the order of a redefinition between two `PLAY`s),
`repltest1`, `asmtest1` (`SND 14` / `15`), `contest1` (the console host checks the instrument statements and strings, 7 cases). **The basic waves are pinned by a golden test** in `synthtest1`: 4 waves x 5 settings (plain, envelope, vibrato + tremolo, glide, wave change mid-note) were rendered with the synthesizer as it was before the instruments (commit `7b7361b`) and the expected sums, RMS and sample values are in the test (tolerance for other CPUs / compilers); the old and the new code are bit-identical on those scenarios, and a deliberate 2 % change of the square wave makes seven checks fail. **`make hosttest`** (`hosttest.sh`, not in `make check`) runs the window host under Xvfb with the disk audio driver and checks the recorded audio (sine, then a redefined square wave): `docs/build-and-test.md`. The sound log (`ENGINE1999_SOUNDLOG`) shows an `instrument n NAME ...` line on the channel for each selection / redefinition.

**Tests of roadmap item 88:** `synthtest1` 413 -> 438 (feedback: harmonics grow, weaker feedback weaker harmonics, `FB 8` finite and within the level, `FMDECAY` lets it fall, out-of-range refused; `ALGO 1` against the chain with the sidebands as Bessel amplitudes, also past a silent middle oscillator; the string round trip carries `FB` and `ALGO`; stereo: the balance law at five positions, the centre bit-identical to the mono render, the mono render unchanged, a position as an event on the time line, two channels at opposite sides, polyphonic voices following the channel, out-of-range refused), `vmtest1` 1555 (+10: `PAN`, `Y`, `SFX` giving the position back), `hosttest.sh` (stereo recording: the third quarter note only in the left channel, the fourth only in the right; the timing is now found in the recording).

**Tests of roadmap item 87:** `synthtest1` +36 (FM sidebands / `MOD` / `FMDECAY` / chains, the cutoff event at once / gliding / `KR` / on an unfiltered instrument, `mml_inst_string()` round trip of all presets, polyphony: chords, tails, voice limit, stealing, busy / silence, vibrato hand-over, a 600-note stress run; also under ASan / UBSan), `vmtest1` +36 (`CUTOFF`, `K`, chords, `INSTRUMENT$`, `POLY`, FM errors, the `SFX` give-back of the cutoff), `repltest1`, `asmtest1`, and `hosttest.sh` now also records a `[ACE]` chord on a `POLY` instrument (0.100 per note) and a `K1` / `K40` cutoff opening (the 8th harmonic 0.0001 -> 0.0195) through the real window host.

**FM operators (roadmap item 87, 2026-11-11).** An oscillator with `FM index` has its phase modulated by the *next* oscillator of the definition (phase modulation, the
"operator" form of FM): the phase offset in radians is `index x (the modulator's output x its level)`, so the modulator's level scales the index too, and a chain
`osc 1 <- osc 2 <- osc 3` is a three-operator stack. `MOD` keeps a modulator out of the mix (it is heard only through the oscillator it modulates), so the
ordinary algorithms are: a carrier + a MOD modulator (two operators), a chain with MOD on the inner ones (stack), or one carrier + a modulator that is also
mixed (a "feedback-free" additive blend). `FMDECAY t` lets all indexes fall exponentially with the time constant t at every new note (the brightness of an
electric piano, a bell, a pluck falls with the note; 0 = constant). Ratios and cents of a modulator work as for any oscillator (ratio 1 = harmonic sidebands,
non-integer ratios = bell-like). Examples: `INSTRUMENT 20, "OSC SINE 0.5 1 0 0.5 FM 3; OSC SINE 1 2 0 0.5 MOD; FMDECAY 0.4; ENV 0 0.8 0 0.3; GAIN 1.8"` (an electric piano
like tone), `"OSC SINE 0.4 1 0 0.5 FM 6; OSC SINE 1 3.5 0 0.5 MOD; FMDECAY 1.5; ENV 0 1.5 0 1; GAIN 1.7"` (a bell). Measured (`synthtest1`): carrier 1000 Hz, modulator 500 Hz,
index 2: the sidebands have the amplitudes of the Bessel functions (0.5 x J1(2) = 0.288 at 1500 Hz), the modulator's level scales the index, `FMDECAY` removes the
sidebands (0.2 s: 0.22 at the start, 0.01 after 0.9 s), a three-operator chain stays within the level. Only the waves' phase is shifted: the band-limiting of
square and saw uses the shifted phase too, so strong FM of those waves can alias a little (sines are the normal carriers and modulators). The editor
`tools/insted.bas` keeps FM / MOD / FMDECAY / POLY of a definition (it has no sliders for them: edit them in its string field and press Return, **Hold** plays it).

**Polyphony (roadmap item 87).** A channel plays one note at a time, with the instrument's whole signal path: a new note while one sounds is legato, a note that follows a
note in its release takes the channel over, and a chord needs one channel per note. An instrument with **`POLY n`** (2..8) changes that for the channels that use it:
the channel then keeps only the *settings* (instrument, envelope, vibrato, tremolo, cutoff) and **every note is played by a voice** that takes a copy of them, from a pool of
`SYNTH_NVOICES` = 32 voice slots shared by all channels (the slots are ordinary channel structures after the 16 channels, so the whole signal path is the same code; the
mixer scales a loud sum down as before). Rules (`synth.c`, `synth_apply`):
- **A `PLAY` event at another time than the channel's last one ends the notes the channel holds** (they *release*: their envelope tails go on sounding under the new note); **`PLAY`
  events at the same time are a chord**; a `STOP` (the end of a note, a rest) releases all held notes. So `PLAY "I20 O3 L8 CDEFG"` with a long release is a run of overlapping tails, and
  `PLAY "I20 [CEG]2 [DFA]2"` is two chords.
- At most `n` notes of a channel sound at once (releasing ones count): the next note takes over the quietest releasing note, else the oldest. A full pool takes the channel's own
  oldest voice, or drops the note if the channel has none (a note is never stolen from another channel).
- A change of **vibrato, tremolo or `CUTOFF`** reaches the notes that sound; **`WAVE`, `ENVELOPE`, `INSTRUMENT`** apply to the notes started after them (a note keeps its envelope);
  `VOLUME` changes all sounding notes, `PITCH` the newest one. Selecting a single-voice instrument releases the notes the channel holds. `PLAYING`, `SOUND OFF`, `SOUND OFF ch` count and end the voices too.
- `[CEG]n` in a `PLAY` string (`mml.c`) emits `MML_CHORD` events for all notes but the last (the VM's `vm_sound_t.chord`, `sdlaud_playchord`: a `PLAY` event that does not move the
  channel's time) and the last as the note with the length; a host without `chord` plays only the last note. Chord notes of a single-voice instrument therefore replace each other
  (only the last is heard) — define `POLY` for chords.
Measured (`synthtest1`, `hosttest.sh`): a chord of three sines of level 0.3 at volume 0.5 gives 0.1 per note (the sum of the gains 1.5 scales it, exactly as before for three channels);
the tail of a note 0.5 s earlier (release 0.6 s) is 0.07 under the next note with POLY and absent without it; 600 random notes on 16 channels with a too small pool are finite, within range and ASan / UBSan clean.

**`INSTRUMENT$(n)` (roadmap item 87):** the definition string of instrument n (0..63) as it is now, the program's own or the factory one (`mml_inst_string()`; the format is the one `INSTRUMENT n, a$` reads,
all the parts a definition has: `PRINT INSTRUMENT$(9)` gives `NAME STRINGS; OSC SAW 0.33 1 -12 0.5; ...; GAIN 2.03`; a name-less one is `NAME USER`; 0..3, the basic waves, give only `NAME SQUARE` etc.
because they are not definable; out of range "Illegal argument"). `INSTRUMENT 20, INSTRUMENT$(11)` copies a preset to take it apart; the name is `MID$(INSTRUMENT$(n),6,...)` up to the first `;`.
Instruction `INSS` (0x190), token 75 in an expression.

**Not done (roadmap 87 / 81):** a review of the presets by ear (the instrument editor now makes tuning easy; the preset gains were calibrated for loudness only), panning once the
output is stereo, an FM feedback path (an operator modulating itself), algorithms beyond the chain (one modulator for two carriers).

## Audio capture (roadmap item 83 step 2, 2026-12-05; movies: step 3)

What the Engine plays can be recorded into a file (window host; `src/av/`, the AV thread of `docs/display-engine.md` "The AV thread and its queue"):

- **Statements** (extension words `BEGIN`, `CAPTURE`, `AUDIO`, `VIDEO`): `BEGIN AUDIO CAPTURE [file$]` starts, `END CAPTURE` / `END AUDIO CAPTURE` / `END ALL CAPTURE` ends it (ending when none runs is no error), `AUDIO FORMAT a$` chooses the format: `WAV` (default), `FLAC`, `OGG` (Vorbis), `MP3`, `OPUS`, `M4A` (AAC; also `AAC`). A name without an extension gets the format's (`"song"` -> `song.wav`); a name with one of the formats' extensions is written in that format (`"song.mp3"` is MP3 whatever `AUDIO FORMAT` says); any other extension is kept and the `AUDIO FORMAT` is used. No name: `audio-YYYYMMDD-HHMMSS-n.<ext>` in the current directory. The name is checked by the security policy in the program's thread like a `SAVE` (a file outside the program's folder is asked about); only plain names and `file:` can take a capture (the AV thread writes with stdio; `mem:`, `local:` ... give "Not supported by device"). A relative name is made absolute when the capture begins, so a later `CHDIR` does not move it. One audio capture at a time ("An audio capture is running"); it runs until it is ended, also after the program that began it has ended, and the Engine closes it when it ends. Errors on the way (ffmpeg missing, a file that cannot be written) are printed on the standard error output by the AV thread, not raised in the program.
- **Keys:** Ctrl + left Shift + left Alt + **A** begins a capture with a generated name in the format of `AUDIO FORMAT`, + **S** stops it (owner's keys, 2026-12-05; the right Shift / AltGr do not count). The keys are the Engine's, a program does not get them.
- **How:** the audio callback (`sdlaud_callback`) hands every block it has rendered (32 bit floats, stereo, 44100 Hz) to `avcap_audio_feed()`, which copies it into a message from a pool of 64 (`avpool_t`, no `malloc()` in the callback; a block bigger than a pooled buffer is split; with the pool empty the block is lost and counted, `avcap_audio_lost()`) and posts it to the AV thread. The capture is switched on only after its `AVM_AUDIO_OPEN` is posted, so every block is newer than the open. WAV is written by the AV thread itself (16 bit); for the other formats it starts **ffmpeg** (`ENGINE1999_FFMPEG`, else `ffmpeg` in `PATH`; `none` = none) with the raw samples on a pipe (`-f f32le -ar 44100 -ac 2 -i pipe:0` plus the codec options), so nothing is written twice; ffmpeg runs in its own process group with the default signal handling, `SIGPIPE` is blocked in the AV thread (an ffmpeg that dies gives `EPIPE` and a report, not the end of the program). Without ffmpeg the capture is written as WAV (the name gets `.wav`) and the report says so. Opus is encoded at 48 kHz (libopus has no 44.1 kHz).
- **Movies** (step 3): `BEGIN AUDIO VIDEO CAPTURE` and the key + **M** put the sound into the video file; see `docs/graphics-subsystem.md` "Video and movie capture". Since then every block carries the time of the audio clock for its first sample (`avcap_audio_feed( ..., t0 )`), and lost blocks are filled with silence in any audio capture (a gap of more than 0.1 s), so a capture's length stays its real time.
- **Late blocks** (2026-12-05, owner's design): every block carries its time in ns; a block that reaches the AV thread more than the allowed lag after it (`av_late()`, 0.5 s) is replaced by as much silence, so the file keeps its time; sound that the callback could not post (its pool was empty) is counted and carried by the next block (`avmsg_t.lost`), and the AV thread writes exactly that much silence before it, and the report line of the capture says how much sound was filled with silence (also for an audio capture alone). ffmpeg runs at nice 10 (`docs/graphics-subsystem.md` "Video and movie capture").
- **Not yet:** the console host has no audio device ("Not available in the console host"; item 83 step 4 may add an offline synthesizer there).
- **Tests:** `avtest1` (pool, formats, the ffmpeg pipe with FLAC, a failing ffmpeg, the WAV fallback, `avcap` begin / feed / end), `vmtest1` (the statements' syntax), `hosttest.sh` (in a window: WAV and MP3 from the statements, the keys).

## Timing and the device buffer (2026-11-15)

Queued events are applied **inside the audio callback**, in blocks of 32 frames (`synth_render_timed()` in `synth.c`), against an audio clock (frames rendered, anchored to the wall clock that the event times are based on; it is resynchronised when it falls more than a buffer plus 50 ms behind or runs more than four buffers ahead). A note therefore starts at its own sample (resolution 0.7 ms) whatever the size of the device buffer. Before, the worker thread applied events by wall time and they took effect at the start of the next callback, so the timing was quantized to the buffer length (23 ms at 1024, 46 ms at 2048; at 2048 the fast passages of the Madrun II title tune sounded delayed and choppy). The worker now only writes the sound log. **`ENGINE1999_AUDIOBUF=n`** (256 .. 16384 samples, default 2048) sets the device buffer for machines that stall the callback (virtual machines); the price is latency (4096 = 93 ms). `synthtest1` checks that buffers of 64 .. 8192 frames give identical samples and that a note begins at its own frame.
