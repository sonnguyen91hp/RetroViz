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
| C | Next colour palette (Shift+C goes back); its name shows across the top |
| P | Peak-hold dots on or off |
| U | Peak dots fall after the hold, or fly upward and vanish |
| L | Auto level on or off (full bar height follows the loudest level reached) |
| H | Compact spectrum (70% height) |
| T | Rhythm trace in the space above a compact spectrum or the road |
| R | Next view: normal spectrum, road A, road B |
| N | Now-playing display: off, above the spectrum, at the bottom |
| K | Analog needles: peak power (fast) or classic VU (smooth) |
| M | Road B car: Camaro style, Challenger style, Mustang style, or none |
| A | Analog needle meters, or LED bars |
| V | VU meters on or off |
| B | 31 or 16 bands |
| F or F11 | Fullscreen or window |
| Ctrl+R | Reload `settings.ini` after editing it |
| Esc | Hide to tray (click the tray icon to bring it back) |

## Colour palettes

The **Colour palette** menu groups them by family, with each palette's style on the right: LED zones (a main colour with warning and clip colours near the top, like real meters), one colour, gradient, or by frequency (each bar its own colour). The VU meters, rhythm trace, analog meter backlight and now-playing dots all follow the chosen palette.

| Palette | Look |
| --- | --- |
| Classic green | Green bars, yellow near the top, red at the very top |
| Amber, VFD cyan, Blue | The same three zones in other colours |
| LCD green, Amber (one colour) | A single colour from bottom to top |
| Fire, Ice | Smooth gradient from bottom to top |
| Rainbow, Sunset | Each bar gets its own colour, from bass to treble |
| Japan: Sakura, Asagi and Shu, Ukiyo-e | Traditional Japanese colours: kurenai, momo, sakura, asagi, yamabuki, shu |
| Space Marine 2: Ultramarines, Imperial gold | Ultramarine blue with gold and red; bronze to gold |
| Darktide: Hive green, Plague | Sickly hive green, bone and rust; a plague gradient across the bands |
| Cyberpunk: Night City yellow, Netrunner HUD, Neon | Signature yellow, HUD red, netrunner cyan, neon magenta |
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

## Display options

- **Analog meters (A):** see the section below.
- **Compact spectrum (H) and rhythm trace (T):** the spectrum shrinks to 70% of its height and
  the space on top shows a monitor-style line that sweeps across every 4 seconds. Every hit in
  the music (kick, snare, hi-hat, a plucked note) makes the line swing up and then down, bigger
  for stronger hits. The number on the right is the tempo in BPM, found from the rhythm of the
  whole spectrum over the last 8 seconds, so it works without heavy bass and follows tempo
  changes within a few seconds. It shows `--` when there is no steady beat.
- **Auto level (L):** the loudest level reached becomes the top of the bars, so loud passages
  reach full height. It relaxes by a few dB per minute so quieter music fills the display again.
- **Peak dots (U):** classic hold-then-fall, or hold-then-fly-up.
- **Demo:** run `RetroViz.exe --demo` to see a built-in test signal without playing music.

## Road view (R)

The spectrum becomes a road running away from you, its edges about 67° from the horizon. Strips shrink and slow down toward the far end at the same rate the road narrows, and the far 30% of the road and the pavement is softened by a light haze in the palette colour. The VU meters are a raised pavement on each side: every LED slat is a slab above the road with its own kerb face, and the whole slab and its kerb light together. The left lane is the left channel and the right lane the right channel. The VU meters are LED wedges in the two triangles beside the far end of the road, and the rhythm trace stays above it.

- **Road A:** each lane holds the bands side by side, bass at the outer edge and treble at the centre line. Bars grow away from you.
- **Road B:** bass is nearest and treble farthest. Each band is a strip across its lane that lights from the road edge toward the centre line. The centre-line paint moves toward you, one dash per beat. With **Road B: strips travel toward you** (on by default) the strips move with the road too: each band slides toward you, leaves at the near end and comes back at the far end, so the frequencies cycle round. The VU slats on the pavement travel with them, at the same speed.
- **Road B lampposts** (on by default): modern street lights (a square column on a tapered pedestal, with a flat LED head) stand on the pavement in matching pairs, one pair every four centre-line dashes. They come toward you with the road, fade in at the far end, pass behind the rhythm panel, and at the near end sink out of view base first. Their lamps pulse with the centre-line glow.
- **Road B turns** (Off, Low, Normal, High; Normal by default): when the music changes a lot (a chorus, a breakdown, a drop, a change of style) or a new track starts, a curve in the road, left or right at random, appears at the far end and comes toward you at the road's own speed: the far end swings first, the whole road bends while you are in it, then it straightens from the far end. At 120 BPM a turn lasts about 10 seconds, longer for slower music. Once a second, RetroViz compares the sound of the last 2 seconds with the 3 seconds before; a change far above what is normal for that song counts. It waits about 15 seconds into the music before judging, and leaves at least 10 seconds between turns. Only the road and the pavement edge bend: the VU columns keep their outer end at the screen edge and get wider or narrower, the lampposts slide but stay upright, and the car stays level but points into the curve by up to 7 degrees, showing a little of its side.
- **Road B car** (M cycles: Camaro style, Challenger style, Mustang style, no car): an outline rear view of a classic muscle car at the bottom centre, as if you are following it. Line art only: outlines in the palette's main colour, tail lamps in its top colour; it dips and the lamps flare on beats.
- The centre line takes the palette colour and glows; the glow swells on each beat and when the VU goes above −3.
- **Road VU wedges: low level at the top** flips the wedges so they fill from the wide top down toward the tip.

The **View** menu holds the three views and both road options.

## Now playing (N)

A scrolling dot-matrix line shows what is playing: the media session Windows knows about (Spotify, YouTube in a browser and most players show artist and title), plus the title of a fullscreen game or app in front. Short text stays still and centred; long text scrolls. Accent marks are removed (Sơn Tùng shows as Son Tung) so the text stays readable on the coarse dots.

## Analog meters (A)

Two wide backlit meters, one per channel, across the whole screen. The scale is a straight line with ticks pointing at the needle pivot: dB from −60 to +6 below the line (red from 0), watts above it. The watts scale is decoration and assumes 0 dB = 100 W into 4 ohms; RetroViz can't know your amplifier's power. The backlight follows the colour palette.

## Settings

`settings.ini` is created next to the exe on first run and saved whenever you change something
from the keys or menu. Edit it while the app is closed for the finer controls:

| Setting | Default | Meaning |
| --- | --- | --- |
| Palette | 0 | Palette number, in the order of the menu (0 is Classic green) |
| Bands | 31 | 31 or 16 |
| MonitorId, MonitorName | empty | The monitor chosen from the menu. Empty means the first secondary monitor |
| ShowPeaks | 1 | Peak-hold dots on or off |
| PeakStyle | 0 | 0 dots fall, 1 dots fly up |
| PeakRiseSpeed | 0.9 | Fly-up speed (full height per second) |
| AnalogVU | 0 | 1 for analog needle meters |
| MeterBallistics | 0 | Analog needles: 0 peak power, 1 classic VU |
| View | 0 | 0 normal spectrum, 1 road A, 2 road B |
| NowPlaying | 2 | Now-playing display: 0 off, 1 above the spectrum, 2 at the bottom |
| RoadBMoves | 1 | Road B strips travel toward you and cycle round |
| RoadBCar | 1 | Road B car: 0 none, 1 Camaro style, 2 Challenger style, 3 Mustang style |
| RoadBLampposts | 1 | Road B lampposts beside the road |
| RoadBTurns | 2 | Road B turns on music changes: 0 off, 1 low, 2 normal, 3 high |
| RoadVuReverse | 0 | 1 = road VU wedges fill from the wide top down |
| NowPlayingSpeed | 30 | Scroll speed in dot columns per second |
| CompactSpectrum | 0 | 1 for a 70% height spectrum |
| RhythmTrace | 1 | Show the rhythm trace when the spectrum is compact |
| AutoLevel | 1 | Bars scale to the loudest level reached |
| AutoLevelDecayDbPerMin | 3 | How fast auto level relaxes for quieter music |
| ShowVU | 1 | VU meters on or off |
| Fullscreen | 1 | Start fullscreen |
| FPS | 60 | Frame cap while music plays |
| DbFloor | -60 | Level shown as an empty bar (dBFS) |
| DbCeiling | -6 | Level shown as a full bar (dBFS) when AutoLevel is off |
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
