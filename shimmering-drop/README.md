# Shimmering Drop 0.6.2

Effect plugin in CLAP format: tremolo > random band-pass > auto-pan > ping-pong delay > reverb > exciter.
It is modeled on Waveformer's "XArcturuGW" chain for the Zoom MS-70CDR. All code is original, no Zoom algorithms are used.

## Installing (Windows, 64-bit)

1. Copy `ShimmeringDrop.clap` from the [Releases](https://github.com/TT1972/TT-Bitwig-Tools/releases) to `C:\Program Files\Common Files\CLAP`. Create the folder if it does not exist.
2. Restart Bitwig or rescan the plug-ins in the settings.
3. Place "Shimmering Drop" after the instrument.

Linux: copy `ShimmeringDrop-linux.clap` to `~/.clap`.

On Windows the plugin has its own window. Bitwig also shows the controls directly in the device, on seven pages.

![Window](window.png)

## Window

- **Drag a control:** mouse up or down. Hold Shift for ten times finer steps.
- **Preset menu** (below the name), sets all controls:
  - MS-70 XArcturuGW: default, matched to recordings of the real pedal
  - MS-70 Clean Lead: the played note stays clean, the effect is only in the tail
  - MS-70 Restless: faster, irregular jumps
  - Drops: faster, wider jumps with ping-pong echo, the played note stays clean
  - Sparse Drops: a few single drops
  - Octave Shimmer: drops with an octave in the reverb
- **Your own presets:** choose "Save as..." in the menu, enter a name, press "Save". If the name exists, "Replace" overwrites it. To delete, click the X at the right of the row, then "Delete?".
  They are stored as files in `%APPDATA%\Shimmering Drop\Presets`, so you can copy and back them up.
- **Double-click:** default value (MS-70). **Mouse wheel:** small steps.
- **Screen:** each dash is a drop, higher = higher pitch. The line at the top shows the tremolo.
- The window can be resized by dragging.

## Controls

| Control | MS-70 (default) | Drops | Effect |
| --- | --- | --- | --- |
| Drop Mix | 50 % | 70 % | Amount of drops |
| Drop Rate | 1/4. | 1/16 | How often the filter jumps |
| Drop Center / Range | 1300 Hz / 58 % | 900 Hz / 100 % | Center and jump range (100 % = ±2 octaves) |
| Drop Reso | 50 % | 80 % | Higher = single harmonics stand out |
| Drop Glide | 8 ms | 8 ms | Higher = smoother transitions |
| Drop Spread | 5 % | 60 % | Difference between left and right |
| Drop Chaos | 0 % | 65 % | Randomness in the timing and level of the drops and in the tremolo speed. 0 % = exactly on the grid |
| Drop Density | 100 % | 65 % | How many steps sound. Less = more pauses |
| Trem Depth / Sync | 0 % / 1/8T | 37 % / 1/8T | Flutter, 6 Hz at 120 BPM. "Free (Hz)" uses Trem Rate |
| Pan Amount / Period | 5 % / 20 beats | 36 % / 20 beats | Slow movement |
| Delay Time | 5 beats | 5 beats | 2.5 s at 120 BPM |
| Delay Feedback / Mix / Tone | 41 % / 63 % / 8900 Hz | 44 % / 50 % / 2500 Hz | |
| Reverb Mix / Decay / Size / Tone / Motion | 31 % / 18 s / 88 % / 11000 Hz / 0 % | 45 % / 9 s / 60 % / 5500 Hz / 40 % | |
| Ping-Pong | 0 % | 100 % | 100 % = echoes change sides. 0 % = each side repeats in place |
| Shimmer | 0 % | 0 % | Additional octave up in the reverb |
| Exciter Low / High | 27 % / 12 % | 50 % / 33 % | |
| Tail Amount | 0 % | 100 % | 100 % = the played note stays clean, drops only in echo and reverb. 0 % = drops on the played note too |
| Tail Duck | 33 % | 60 % | Echo and reverb step back while you play and come forward afterwards |
| Mix / Output | 100 % / 9 dB | 100 % / 0 dB | The output is softly limited to 0 dB |

The random values depend on the song position, so the same bar sounds the same on every playback.

## Building

`source/build.sh` (Linux with g++ and g++-mingw-w64-x86-64). `test/host.cpp` and `test/gui_host.cpp` are small test hosts, `test/reopen.cpp` checks opening and closing the window repeatedly.
`clap-include` comes from https://github.com/free-audio/clap (MIT license, see LICENSE-clap).

Font in the window: Barlow Condensed, SIL Open Font License 1.1 (fonts/OFL.txt).
