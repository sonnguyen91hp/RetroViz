# RetroViz

A lightweight 80s/90s hi-fi style audio visualizer for Windows: LED-segment spectrum bars with
peak-hold dots and left/right VU meters, drawn on a black "glass" display. It listens to whatever
Windows is playing (WASAPI loopback), so it works with Spotify, YouTube, games, anything.

Built to sit fullscreen on a second monitor while you work: one small exe, below-normal process
priority, 60 fps while music plays and almost nothing when it is quiet.

## Install and run

1. Download `RetroViz.zip` from the latest [release](../../releases).
2. Unzip it into a folder you can write to, for example `C:\Tools\RetroViz`.
3. Double-click `RetroViz.exe`. It opens fullscreen on your second monitor (or the only one).

Windows SmartScreen may warn the first time because the exe isn't code-signed: choose
**More info, then Run anyway**.

It lives in the system tray. Right-click the tray icon or the display for the menu, where you can
also turn on **Start with Windows**.

## Keys (click the display first)

| Key | Does |
| --- | --- |
| C | Next colour: green, amber, VFD cyan, blue |
| B | 31 or 16 bands |
| V | Show or hide the VU meters |
| M | Move to the next monitor |
| F or F11 | Fullscreen or window |
| Esc | Hide to tray (click the tray icon to bring it back) |

## Settings

`settings.ini` is created next to the exe on first run and saved whenever you change something
from the keys or menu. Edit it while the app is closed for the finer controls:

| Setting | Default | Meaning |
| --- | --- | --- |
| Colour | 0 | 0 green, 1 amber, 2 VFD cyan, 3 blue |
| Bands | 31 | 31 or 16 |
| Monitor | -1 | -1 picks the first secondary monitor, otherwise 0, 1, 2... |
| ShowVU | 1 | VU meters on or off |
| Fullscreen | 1 | Start fullscreen |
| FPS | 60 | Frame cap while music plays |
| DbFloor | -60 | Level shown as an empty bar (dBFS) |
| DbCeiling | -6 | Level shown as a full bar (dBFS). Lower it if bars look short |
| TiltDbPerOctave | 2.0 | Lifts highs and lowers lows so a typical mix looks even |
| FallSpeed | 1.4 | Bar fall speed (full height per second) |
| PeakHoldSeconds | 1.5 | How long peak dots hang before dropping |
| PeakFallSpeed | 0.7 | Peak dot fall speed |
| VuZeroAtDbfs | -18 | Digital level that reads 0 VU |

## Building from source

Every push builds automatically on GitHub Actions; tags named `v*` publish a release.
To build locally you need Visual Studio 2022 (Desktop C++) or the Build Tools, and CMake:

```
cmake -S . -B build -A x64
cmake --build build --config Release
```

## How it works

- `src/audio.cpp`: WASAPI loopback capture on a background thread into a ring buffer; follows
  the default output device when you switch it.
- `src/dsp.cpp`: 4096-point FFT (Hann window), ISO 1/3-octave bands, LED-style ballistics,
  peak hold, and VU meters with ~300 ms ballistics.
- `src/render.cpp`: Direct2D. The unlit segment grid and labels are cached in a bitmap, so each
  frame only draws the lit segments.
- `src/main.cpp`: window, monitor placement, tray, menu, keys, frame pacing.
