# Lazer Stick 0.4.2

Instrument in CLAP format for the falling laser tones from "Oxygène, Pt. 2", played with an X/Y pad.
It is modeled on the iVCS3 patch "Oxygene2 Lazer" (PaulSchilling), without its sequence. All code is original.

## Installing (Windows, 64-bit)

1. Copy `LazerStick.clap` from the [Releases](https://github.com/TT1972/TT-Bitwig-Tools/releases) to `C:\Program Files\Common Files\CLAP`.
2. Restart Bitwig or rescan the plug-ins.
3. Put "Lazer Stick" on an instrument track as the instrument. It makes the sound itself and needs no input signal.

![Window](window.png)

## Playing

- **Pad:** press the left mouse button and drag. X = speed of the lasers, Y = pitch. Release = fade out.
- **Right mouse button:** change the position without triggering a sound.
- **Attack:** a single shot. Hold it down to sustain the sound.
- **Hold:** continuous sound until you switch it off again.
- **Pad plays:** off = the pad only controls, notes come from Attack or MIDI.
- **MIDI notes** trigger the sound too. With "Keys" (Key Track) at 100 %, the key also sets the pitch, C3 (note 60) = unchanged.
- Stick X, Stick Y and Attack Button are normal parameters: you can automate them and map them to hardware controls.
- Presets and controls work as in Shimmering Drop: Shift = finer, double-click = default value, "Save as..." for your own presets
  (folder `%APPDATA%\Lazer Stick\Presets`).

## Tempo sync

Both switches are off by default, and the sound is then not synced to the tempo.

- **Speed (Ramp Oscillator):** Free > Sync > Sync + T. The X value snaps to the nearest note value: 2 bars to 1/64, with "Sync + T" also triplets.
  While the song plays, every laser is on Bitwig's grid, no matter when it was triggered. When the song is stopped, the first laser starts on the trigger, at song tempo.
- **Echo:** the echo time snaps to the nearest note value, including dotted and triplet values, up to 1.5 s.
- "2 bars" and "1 bar" assume 4 quarter notes per bar.
- Built-in presets leave the switches unchanged, your own presets save them.
- In Bitwig both are on the "Sync" control page.

## Drift

Four controls for the unrest of analog parts, 0 % by default. The preset "Old Machine" turns them up. Bitwig control page "Drift".

| Control | Effect | Measured at 100 % |
| --- | --- | --- |
| Pitch Drift | The pitch wanders slowly, and each laser is tuned a little differently | typically 2 semitones, just under 6 at most |
| Speed Drift | The laser speed varies, slowly and from laser to laser | typically 26 % |
| Filter Drift | The cutoff wanders over a few seconds | not measured, by design typically 1/2 octave |
| Tape Drift | Wow and flutter of the tape echo, only audible in the echo | typically 90 cents |

With tempo sync on, the laser speed stays exact and Speed Drift has no effect. The drift is random, so no two passes sound exactly alike.

## Two designs

"Design" at the top right switches between them, and the plugin remembers the choice (`%APPDATA%\Lazer Stick\settings.ini`). Sound, presets and projects are not affected.

- **Studio 1974:** faders, with a glowing screen as the pad.
- **Synthi:** knobs and a joystick in the style of the VCS3. Turn knobs by dragging up or down. The joystick follows the mouse within the red dashed area.
  The lamp in the Ramp Oscillator blinks with every laser, the one in the Envelope Shaper shows the envelope.

## Controls

| Control | Default | Effect | Counterpart in the VCS3 patch |
| --- | --- | --- | --- |
| Speed / X Rng | 6 Hz / 3 oct | Speed at the center of the pad, range to the left and right | Oscillator 3, Stick Range |
| Pitch / Y Rng | 1450 Hz / 2 oct | Pitch at the center, range up and down | Oscillator 1, Stick Range |
| Glide | 80 ms | Inertia of the stick | - |
| Sweep | 5.6 oct | How far each laser falls | Oscillator 3 > Frequency 1 |
| Shape | 0 % | 0 = falling, 50 = up and down, 100 = rising | Shape Oscillator 3 |
| Wave | 65 % | 0 = sine, higher = more harmonics | Shape Oscillator 1 |
| Attack / On / Decay | 5 ms / 250 ms / 2.5 s | Envelope | Envelope Shaper |
| X>Dec | -30 % | The decay depends on the X value. Negative = fast lasers fade out sooner | Stick > Decay |
| Cutoff / Reso / Env | 1800 Hz / 10 % / 2 oct | Low-pass, opened by the envelope | Trapezoid > Filter |
| Echo Time / Fdbk / Mix / Side / Tone | 350 ms / 35 % / 80 % / 85 % / 6 kHz | Side 100 % = tone hard left, echo hard right | Tape echo in the original |
| Reverb Mix / Decay | 25 % / 3.5 s | Reverb | - |
| Keys / Level | 0 % / 0 dB | Key tracking, volume | - |

## Building

`source/build.sh` (Linux with g++ and g++-mingw-w64-x86-64). `test/host.cpp` plays a script offline, `test/gui_host.cpp` checks the window, `test/reopen.cpp` opens and closes it repeatedly.
`clap-include`: https://github.com/free-audio/clap (MIT).
Font: Barlow Condensed, SIL Open Font License 1.1 (fonts/OFL.txt).
