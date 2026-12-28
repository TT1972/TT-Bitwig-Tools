# Capture 0.4.1 for Bitwig

Puts notes you have just played into a new launcher clip, afterwards, at the press of a button. It has two parts:

- **Capture (CLAP note effect)** sits on a central track, or on the track itself, and times every note exactly, straight from the audio engine. It passes all notes through unchanged and has no controls.
- **Capture (controller script)** has the buttons and creates the clip. It does not use a MIDI port, so your keyboard script stays in place.

The two talk to each other over UDP port 47611 on your own computer.

The script also works without the plugin, but then the timing is approximate: Bitwig reports notes to scripts only roughly timed.

Example from the built-in timing test, in Bitwig on Windows: 0.0 ms spread with the plugin, 17 ms without.

## Installing (Windows)

1. Copy `Capture.clap` to `C:\Program Files\Common Files\CLAP`.
2. Copy `Capture.control.js` to `%USERPROFILE%\Documents\Bitwig Studio\Controller Scripts\Capture\`.
3. If "Capture" is not listed yet: in the Bitwig settings under Controllers, add it manually, vendor "TT-Tools", name "Capture".
4. Add the plugin in one of two ways:
   - **Central (recommended):** create an instrument track with nothing but "Capture" on it. Leave its input on "All inputs" and set its monitoring to "On". One such track serves the whole project, so it is a good thing to have in your project template.
   - **Per track:** put "Capture" on the track as the first device, before the instrument.

The buttons are in the project window, in the Studio I/O panel.

## Capturing

1. Select the track you want to play, not the central one, and play, with the transport stopped or running.
2. Press "Capture". "Bars" sets the maximum number of bars to capture (1, 2, 4 or 8).
3. "Earlier" extends the captured clip at the front by one bar of what you played before, "Less" takes one away again. The end stays where it is. Empty bars are skipped. Both write the clip again, so use them before you edit the notes.

- Transport running: the notes stay on the bar grid. Transport stopped: the clip starts with the first note, based on the project tempo.
- Only the last section is captured. Start, stop, tempo changes and jumps off the bar grid begin a new one.
- With the plugin, the script remembers which track was selected for each of the last 4000 notes and captures only those of the selected track. Moving or renaming a track starts its buffer afresh. Without the plugin, changing the track clears the buffer. "Clear" empties everything.
- Clips that already have content are never written to.
- The message after capturing says so if the plugin was not found.

The script recognizes the plugin that belongs to the selected track by comparing its notes with those Bitwig reports. That needs at least one note played while the track is selected.

## Timing test

1. Open an empty test project and select an instrument track with a short sound and the Capture plugin on the track itself. A central plugin does not hear clips on other tracks, so the test then says "not on this track". Turn off arpeggiators and other note FX.
2. Press "Timing test" and do not play. The script creates a clip named "Timing test", plays it twice and stops.
3. "Result" then shows one set of values for the plugin and one for Bitwig's own reports.

| Value | Meaning |
|---|---|
| spread | 95% of the notes are at most this far off the grid. As a guide: up to 5 ms is good, up to 12 ms is usable, anything above is too inaccurate. |
| notes | Notes detected, out of 64. |
| offset | Constant distance from the song position. For Bitwig's reports it is saved in the controller settings and subtracted when capturing. |

## Limits

- Pitch bend, sustain pedal and aftertouch are not captured.
- If a clip is playing on the selected track, a plugin on that track captures its notes too. A central plugin does not.
- Notes are placed on a grid of 1/128 beat (4 ms at 120 BPM).

## Building and testing

`source/build.sh` builds the plugin (Linux with `g++` and `g++-mingw-w64-x86-64`). `node test/sim.js` runs the script against a simulated Bitwig. `source/test/host.cpp` plays a test pattern through the plugin; packets recorded from it can be given to `sim.js` as a file.
