# TT-Bitwig-Tools

Small plugins and scripts for Bitwig Studio.

| Folder | What | Version |
| --- | --- | --- |
| [shimmering-drop](shimmering-drop) | Effect (CLAP): random filter drops with echo and reverb | 0.6.2 |
| [particle-reverb](particle-reverb) | Effect (CLAP): reverb made of grains with three modes, from pad to pitch chaos | 0.1.0 |
| [lazer-stick](lazer-stick) | Instrument (CLAP): falling laser tones with an X/Y pad | 0.4.2 |
| [bitwig-capture](bitwig-capture) | Note effect (CLAP) and controller script: put notes you just played into a clip afterwards. | 0.4.1 |

Ready-to-install files are under [Releases](https://github.com/TT1972/TT-Bitwig-Tools/releases), one entry per tool and version. Each folder's README has the instructions.

## Building

The plugins need Linux with `g++` and `g++-mingw-w64-x86-64`:

```
shimmering-drop/source/build.sh
particle-reverb/source/build.sh
lazer-stick/source/build.sh
bitwig-capture/source/build.sh
```

The results go to `source/build/` and are not checked in. Test the capture script with `node bitwig-capture/test/sim.js`.

## License

[MIT](LICENSE). Included third-party parts: the [CLAP](https://github.com/free-audio/clap) headers (MIT) and the font Barlow Condensed (SIL Open Font License 1.1).

This is an independent project. It is not affiliated with or endorsed by Bitwig, Zoom or any other company or artist named here. Names are only used to describe what the tools work with or are modeled on.
