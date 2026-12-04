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
4. Right-click the display, open **Show on monitor** and pick the screen it should live on.
   That choice is saved and it always opens there, even if other monitors are added or removed.

Windows SmartScreen may warn the first time because the exe isn't code-signed: choose
**More info, then Run anyway**.

It lives in the system tray. Right-click the tray icon or the display for the menu, where you can
also turn on **Start with Windows**.

## Keys (click the display first)

| Key | Does |
| --- | --- |
| 1 to 9 | Show on that monitor (numbers match the **Show on monitor** menu) |
| C | Next colour palette |
| P | Peak-hold dots on or off |
| V | VU meters on or off |
| B | 31 or 16 bands |
| F or F11 | Fullscreen or window |
| R | Reload `settings.ini` after editing it |
| Esc | Hide to tray (click the tray icon to bring it back) |

## Colour palettes

| Palette | Look |
| --- | --- |
| Classic green | Green bars, yellow near the top, red at the very top |
| Amber, VFD cyan, Blue | The same three zones in other colours |
| LCD green, Amber (one colour) | A single colour from bottom to top |
| Fire, Ice | Smooth gradient from bottom to top |
| Rainbow, Sunset | Each bar gets its own colour, from bass to treble |
| Custom | Your own colours from `settings.ini` |

### Making your own palette

Pick **Custom** in the palette menu, then edit these lines in `settings.ini` and press **R**:

```
CustomColours=#3DFF6E, 0.70:#FFD23A, 0.86:#FF3B2F
CustomDirection=height
CustomBlend=0
```

- `CustomColours`: colours from the bottom of the bar to the top. A number before a colour
  (`0.70:`) says where it starts, from 0 (bottom) to 1 (top). Without numbers the colours are
  spread evenly.
- `CustomDirection`: `height` colours each bar from bottom to top; `frequency` gives each bar
  one colour, from bass (left) to treble (right).
- `CustomBlend`: `0` for hard steps like real LEDs, `1` for a smooth gradient.

Example, purple to pink to white, blended: `CustomColours=#7A3DFF, #FF3DC8, #FFFFFF` with `CustomBlend=1`.

## Settings

`settings.ini` is created next to the exe on first run and saved whenever you change something
from the keys or menu. Edit it while the app is closed for the finer controls:

| Setting | Default | Meaning |
| --- | --- | --- |
| Palette | 0 | Palette number, in the order of the menu (0 is Classic green) |
| Bands | 31 | 31 or 16 |
| MonitorId, MonitorName | empty | The monitor chosen from the menu. Empty means the first secondary monitor |
| ShowPeaks | 1 | Peak-hold dots on or off |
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

Every push builds automatically on GitHub Actions. When the version in `CMakeLists.txt` changes, the build publishes a new release with `RetroViz.zip` attached.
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
