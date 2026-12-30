# Random Filter 0.1.0

Effect plugin in CLAP format: a resonant filter that jumps to a new random cutoff on every step of the beat.
It is inspired by the RndmFLTR effect of the Zoom MS-70CDR+: the same four controls (type, speed, balance, volume), plus controls for what the pedal keeps fixed. All code is original, no Zoom algorithms are used, and it is not an exact copy.

## Installing (Windows, 64-bit)

1. Copy `RandomFilter.clap` from the [Releases](https://github.com/TT1972/TT-Bitwig-Tools/releases) to `C:\Program Files\Common Files\CLAP`. Create the folder if it does not exist.
2. Restart Bitwig or rescan the plug-ins in the settings.
3. Place "Random Filter" after an instrument or on an audio track.

Linux: copy `RandomFilter-linux.clap` to `~/.clap`. There is no plugin window on Linux, the controls appear in the host.

On Windows the plugin has its own window. Bitwig also shows the controls directly in the device, on three pages.

![Window](window.png)

## Window

- **Display:** the filter curve as it sounds right now (right channel darker when Spread is up). The marks at the bottom are the last ten steps, the bracket is the range the cutoff can land in. **Drag in the display** to set Center (left/right) and Reso (up/down).
- **Faders:** drag up or down, hold Shift for ten times finer steps, double-click for the default, mouse wheel for small steps.
- **Dice:** a new random pattern. The lamps show the current step.
- **Preset menu** (below the name): eight built-in presets. "Save as..." stores your own as files in `%APPDATA%\Random Filter\Presets`. To delete one, click the X at the right of its row, then "Delete?".

## Controls

| Control | Default | Effect |
| --- | --- | --- |
| Type | LPF | High-pass, band-pass or low-pass |
| Sync | 1/8 | Length of a step, 8 beats to 1/32. "Free (Hz)" uses Speed instead |
| Speed | 4 Hz | Steps per second when Sync is "Free (Hz)", 0.1 to 30 Hz |
| Balance | 90 % | Original (0 %) to filtered signal (100 %) |
| Volume | 0 dB | Output level |
| Center | 900 Hz | Middle of the random cutoffs |
| Range | 2 oct | How far the cutoff can jump up and down from Center |
| Reso | 55 % | Higher = more pronounced, single harmonics stand out |
| Slope | 12 dB | Steepness per octave: 12 dB or 24 dB |
| Glide | 8 ms | 0 = hard jumps, high values = the cutoff wanders |
| Spread | 0 % | 100 % = left and right jump independently |
| Loop | Off | Repeats the first 2 to 32 steps, which turns the random values into a sequence |
| Pattern | 1 | Picks one of 100 random sequences |

With Sync on, the random values depend on the song position, so the same bar sounds the same on every playback. The filtered signal is softly limited at 0 dB so that high resonance cannot get out of hand.

The preset "MS-70 Dotted Band" uses values estimated from recordings of a real pedal playing a longer effect chain. The other presets are free sounds.

## Building

`source/build.sh` (Linux with g++ and g++-mingw-w64-x86-64). `test/host.cpp` and `test/gui_host.cpp` are small test hosts, `test/reopen.cpp` checks opening and closing the window repeatedly.
`clap-include` comes from https://github.com/free-audio/clap (MIT license, see LICENSE-clap).

Font in the window: Barlow Condensed, SIL Open Font License 1.1 (fonts/OFL.txt).
