# Particle Reverb 0.1.0

Reverb plugin in CLAP format. Chords turn into a slowly moving pad made of many small overlapping grains.
It is modeled on the "Particle Reverb" of the Zoom MS-70CDR+, which has the same three modes as the "Particle Verb" of the Line 6 M9 (Zoom names that effect as the model in the documentation of the older MS-70CDR). Both makers publish only the controls and a short description, so the inner workings here are an own design. No Zoom or Line 6 algorithms are used, and it has not yet been compared with a recording of the pedal.

## Installing (Windows, 64-bit)

1. Copy `ParticleReverb.clap` from the [Releases](https://github.com/TT1972/TT-Bitwig-Tools/releases) to `C:\Program Files\Common Files\CLAP`. Create the folder if it does not exist.
2. Restart Bitwig or rescan the plug-ins in the settings.
3. Place "Particle Reverb" after the instrument.

Linux: copy `ParticleReverb-linux.clap` to `~/.clap`.

On Windows the plugin has its own window. Bitwig also shows the controls directly in the device, on three pages.

![Window](window.png)

## Modes

- **Stable:** no pitch shift, only slight detuning. A soft modulated pad.
- **Critical:** every pass through the reverb is a little higher, so the tail slowly rises.
- **Hazard:** the grains drift further apart, and some of them jump by an octave or a fifth or play backwards. With Decay at the top and little Chaos the reverb can feed itself and go on without end. Turn Decay down to stop it.

## Controls

| Control | Default | Effect |
| --- | --- | --- |
| Mode, Decay, Gain, Mix, Mono | Stable, 75 %, 100 %, 60 %, off | The controls of the pedal. Decay runs from about 0.5 to 20 s, less with a low Tone. Gain is the level of the reverb, Mono only affects the reverb |
| Grain Size | 220 ms | Short = grainy, long = smooth |
| Scatter | 450 ms | How far back in time the grains reach. Low = dense and small, high = wide and blurred |
| Swell | 50 % | Higher = the reverb blooms later and more softly |
| Detune | 8 ct | Random detuning of each grain, up to this value |
| Rise | 40 % | Upward pitch per pass, up to 25 ct (Critical and Hazard) |
| Chaos | 50 % | How many grains jump (Hazard) |
| Tone / Low Cut | 7000 Hz / 90 Hz | Filters in the feedback: the tail gets darker or thinner with time |
| Width | 100 % | Stereo width of the reverb |
| Level | 0 dB | Output level |
| Freeze | off | Holds the current sound without end. New notes stay dry until Freeze is off |

The pedal's TAIL switch is missing, because the host decides what happens when a device is switched off.

## Window

- **Drag a fader:** mouse up or down. Hold Shift for ten times finer steps. **Double-click:** default value. **Mouse wheel:** small steps.
- **Preset menu** (below the name): Stable Pad, Critical Rise, Hazard, Slow Bloom, Small Dust, Ascension, Octave Swarm, Meltdown.
- **Your own presets:** choose "Save as..." in the menu. They are stored as files in `%APPDATA%\Particle Reverb\Presets`. To delete, click the X at the right of the row, then "Delete?".
- **Screen:** each light is a grain. Left/right = stereo position, height = pitch change. Yellow = jumped up, blue = down or backwards.
- Pale faders have no effect in the current mode.
- The window can be resized by dragging.

## Building

`source/build.sh` (Linux with g++ and g++-mingw-w64-x86-64). `test/host.cpp` and `test/gui_host.cpp` are small test hosts, `test/reopen.cpp` checks opening and closing the window repeatedly.
`clap-include` comes from https://github.com/free-audio/clap (MIT license, see LICENSE-clap).

Font in the window: Barlow Condensed, SIL Open Font License 1.1 (fonts/OFL.txt).
