# Ducker

A **ducker** audio plugin (VST3 / AU / AAX) built with [JUCE](https://juce.com).

Ducker turns your sound down in a shape you draw, and brings it back up. The
**curve** in its window is the gain over one beat division: drag its points,
double-click to add or take one away, or start from one of six **SHAPE** keys.
With **Sync** it plays on every division of the host's tempo, the sidechain pump
without any routing; with **Key** each hit on a **sidechain** starts it (a bass
out of the kick's way, music under a voice). A latching **DUCK** key ducks by
hand, like a radio desk's talkover. It works in Ableton Live, Logic, FL Studio,
Reaper or any VST3/AU host, and in Pro Tools (AAX; see [Pro Tools](#pro-tools)).

The user manual is [`docs/manual/index.html`](docs/manual/index.html): open it
in a browser. It covers installing, every control with its range and default,
the lights and meters, routing the key in each DAW, presets and
troubleshooting. When you change a control or a default, update the manual in
the same pull request.

## Parameters

| Control       | Range (default)          | What it does |
|---------------|--------------------------|--------------|
| **Duck**      | on / off (off)           | The DUCK key: all of Depth for as long as it is down, whatever the source. |
| **Source**    | Key / Sync (Sync)        | What starts the curve: the sidechain key, or the host's beat. |
| **Threshold** | -60 – 0 dB (-30 dB)      | How loud the key must get to start the curve (Key). It has to fall 3 dB under to let go. |
| **Rate**      | 1/1 – 1/16 (1/4)         | The curve's length: one division of the beat, in either mode. |
| **Depth**     | 0 – 60 dB (12 dB)        | How far down the bottom of the window is. A change glides rather than steps. |
| **Smooth**    | 0 – 50 ms (2 ms)         | Rounds off any step in the curve, so a hard edge doesn't click. |
| **Shift**     | -50 – +50 % (0 %)        | Moves the curve later (or earlier) through the division. |

The **curve** isn't a parameter (a host can't automate a list of points): it is
2 to 16 points from the start of the division to its end, each at a height from
unity to all of Depth, joined by a curve that never overshoots them (a monotone
cubic). Presets and the project keep it beside the parameters.

The sidechain is a second input bus, mono or stereo (Pro Tools' key input is mono).
With none routed the key is silent: Key never ducks, while Sync and the DUCK key
still do. Sync follows the host's position while it plays; with the transport
stopped it keeps time on its own at the host's tempo (120 BPM in the standalone app).

## User interface

The editor uses the **Zanders Plugins Designs** rack look shared by every Zanders
plugin: a brushed-aluminium faceplate (black anodised in dark mode) with corner
screws and engraved legends, 600 × 500, scaling proportionally up to 2×.

- **Header:** the wordmark, the preset window and the **Light / Dark / Auto** theme
  switch; under them the LEDs: **KEY** green = the key over the threshold, **DCK**
  red = ducking, with the gain, **BPM** blue = a blink at the top of each division,
  with the host's tempo.
- **The window:** the curve in amber over one division, a dB scale on the left
  (0 dB to -Depth) and the division's quarters under it. Its points are handles:
  drag one (the ends stay on the start and end of the division; an inner point
  can't pass its neighbours), double-click the window to add one, double-click a
  point (or choose it and press Delete) to take it away, or nudge the chosen one
  with the arrow keys (Shift for fine steps). Behind the curve the playhead writes
  the sound in as it passes: the input faintly, what comes out in green, so the
  green follows the curve. A bead rides the curve where the gain is now and glows
  as hard as it ducks (`(gain dB / 48)^1.25`). Nothing on the plate shakes.
- **The strip:** the **SHAPE** keys (PUMP, SNAP, GATE, RAMP, SWELL, OFFBEAT: each
  loads its curve, and the one whose curve is drawn stays lit), **RATE**, **SOURCE**
  (Key / Sync) with the latching **DUCK** key, and **Threshold** with the key's
  level meter over it (it sits back in Sync); then the **Depth** knob, and the
  **Smooth** and **Shift** knobs. A double-click puts a knob or the fader back to its
  default.

Auto follows the computer's dark-mode setting; the theme choice is saved once per
user and shared by every Zanders plugin.

Everything is drawn with native JUCE (`paint()` + a custom `LookAndFeel`). The
design-system parts live in the plugin-neutral [`Source/Zanders/`](Source/Zanders/)
module (shared with every Zanders plug-in); a 60 Hz timer reads the engine's
published phase, curve value, gain, input level and key level to drive the window,
the key meter and the LEDs. The two UI fonts (Barlow Condensed + IBM Plex Mono, both
OFL) are embedded as `BinaryData`: see [`Fonts/`](Fonts/).

## Presets

The black window in the header shows the preset in use. Its **‹ ›** arrows step
through the presets (Init, then A–Z, wrapping round); clicking the name opens the
**presets panel**: the library (a click loads a preset and keeps the panel open so
you can audition; a double-click loads it and closes the panel; **↑ / ↓** step), plus
**SAVE AS · UPDATE · DELETE** for the preset in use and **IMPORT · EXPORT · FOLDER**
for files.

A preset holds the sound: the **curve**, **Source, Threshold, Rate, Depth, Smooth**
and **Shift**. The DUCK key is the performance, so loading a preset never presses or
releases it. Presets are `.ducker` files in `~/Library/Audio/Presets/Zanders/Ducker`
on macOS (`%APPDATA%\Zanders\Ducker\Presets` on Windows); the curve is a `CURVE`
element of `POINT`s beside the parameters, and a preset without one gets PUMP. The
name of the one in use is saved with the DAW project. **Init** returns every setting
to its default, the curve to PUMP.

Ducker comes with seven factory presets, written into the folder the first time
the presets are opened (one you delete stays deleted):

| Preset | Curve | Source | Rate | Depth | Smooth | For |
|---|---|---|---|---|---|---|
| **Voice Over** | SWELL | Key, -36 dB | 1/2 | 9 dB | 12 ms | Music under a voice, swelling back after the sentence |
| **Kick Duck** | SNAP | Key, -20 dB | 1/4 | 18 dB | 1 ms | A bass keyed from the kick |
| **Sync Pump** | PUMP | Sync | 1/4 | 30 dB | 2 ms | The pumping pad, no sidechain needed |
| **Eighth Chop** | GATE | Sync | 1/8 | 48 dB | 1 ms | A hard eighth-note chop |
| **Half-Time Swell** | SWELL | Sync | 1/2 | 18 dB | 4 ms | A slow swell over every half note |
| **Offbeat** | OFFBEAT | Sync | 1/4 | 24 dB | 2 ms | Down between the beats, up on them |
| **Gentle Duck** | PUMP | Key, -30 dB | 1/4 | 4 dB | 6 ms | Just enough room for the key |

The preset code (`PresetManager`, `PresetWindow`, `PresetsPanel`) lives in the
shared [`Source/Zanders/`](Source/Zanders/) module. `PresetManager::Config::extra`
lets a plug-in keep settings that aren't parameters (here the curve) in its presets
and saved state; Ducker's factory set, file type and curve hooks are in
`DuckerAudioProcessor::presetConfig()`.

## How it works

The curve gives the gain over one division, `g` from 1 (unity) to 0 (all of Depth):
the sound goes down by `(1 - g) × Depth` decibels. The editor's curve is sampled into
a 257-point table the audio thread reads lock-free.

- **Sync:** the playhead is the host's position (or a clock of its own at the host's
  tempo while the transport is stopped) through the Rate division, minus Shift.
- **Key:** each time the key rises over the threshold the playhead starts at the
  curve's beginning. While the key stays loud it waits at the curve's lowest point,
  so a long note or a sentence keeps the sound down; then it plays out over the
  Rate length and rests at the curve's end. The key's level is an instant peak
  follower with a 30 ms decay.
- **DUCK:** the gain goes to all of Depth.

Smooth is a one-pole filter on `g`; Depth glides at 60 dB per 50 ms. At unity the
samples pass through untouched, with no latency, and the gain's `exp()` is paid only
when it moves. The DSP makes no allocations on the audio thread. See
`Source/DuckerEngine.h` and `Source/DuckCurve.h`.

## Building

Requires **CMake ≥ 3.22** and a C++17 compiler. JUCE is pulled automatically via
CMake `FetchContent` (no manual download). The first configure clones JUCE, so it
needs network access to GitHub.

```sh
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

Build products land under `build/Ducker_artefacts/Release/`:

- **Windows:** `VST3/Ducker.vst3` and `AAX/Ducker.aaxplugin`
- **macOS:** `VST3/Ducker.vst3`, `AU/Ducker.component` and `AAX/Ducker.aaxplugin`
- **Linux:** `VST3/Ducker.vst3` (Avid has no AAX for Linux)
- A **Standalone** app is also built for quick testing without a host.

### Offline / locked-down builds

If GitHub egress is blocked, point CMake at a local JUCE checkout instead of
FetchContent:

```sh
cmake -B build -DJUCE_PATH=/path/to/JUCE -DCMAKE_BUILD_TYPE=Release
```

### macOS universal binary

```sh
cmake -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64"
```

The plug-ins run on macOS 10.13 or later: `CMakeLists.txt` sets
`CMAKE_OSX_DEPLOYMENT_TARGET`, because left unset it follows the SDK (macOS 26 with
Xcode 26) and the binaries refuse to load on anything older.

### macOS installer (.pkg)

After a Release build, package the plug-ins into a double-clickable installer
that drops each format in its standard system folder automatically — VST3 into
`/Library/Audio/Plug-Ins/VST3`, the Audio Unit into
`/Library/Audio/Plug-Ins/Components`, the AAX into
`/Library/Application Support/Avid/Audio/Plug-Ins`, and the Standalone app into
`/Applications`:

```sh
cmake -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64"
cmake --build build --config Release
packaging/build_installer.sh
```

The installer lands at `build/installer/Ducker-macOS-v<version>-Installer.pkg`.
It offers a **Customize** screen so users can deselect formats, and the version
is read from `CMakeLists.txt`. Every bundle is non-relocatable, so it always lands
in those folders rather than on another copy of Ducker that Installer finds on
the disk. To sign it for distribution, set a Developer ID:

```sh
SIGN_IDENTITY="Developer ID Installer: Your Name (TEAMID)" packaging/build_installer.sh
```

Without a signing identity the `.pkg` is unsigned, so Gatekeeper blocks it on first
open: allow it under **System Settings → Privacy & Security** (**Open Anyway**).

### macOS uninstaller (.pkg)

macOS Installer has no uninstall mode, so Ducker ships a second package that
installs nothing and runs `packaging/uninstall.sh`:

```sh
packaging/build_uninstaller.sh
```

It lands at `build/installer/Ducker-macOS-v<version>-Uninstaller.pkg` (signed the
same way, with `SIGN_IDENTITY`). It removes the VST3, AU, AAX and app, any copies of the
plug-ins in a user's own `~/Library/Audio/Plug-Ins`, and the installer's receipts,
keeping settings and presets. `sudo packaging/uninstall.sh` does the same without
the package. Attach it to a release next to the installer.

### Windows installer (.exe)

On Windows, with [Inno Setup](https://jrsoftware.org/isinfo.php) 6.3 or later
installed, `packaging/windows/build-installer.ps1` builds
`dist/Ducker-Windows-v<version>-Setup.exe` after a Release build. It installs
the VST3 in `C:\Program Files\Common Files\VST3`, the AAX in
`C:\Program Files\Common Files\Avid\Audio\Plug-Ins` and the standalone app in
`C:\Program Files\ZandersAudio\Ducker`, each one optional. Settings → Apps,
or **Uninstall Ducker** in the Start menu, removes them. The Build workflow builds
and tests it (see [CI](#ci)); attach its `Ducker-Windows-Installer` artifact to a
release.

### Linux build dependencies

```sh
sudo apt install libasound2-dev libfreetype-dev libfontconfig1-dev \
  libx11-dev libxcomposite-dev libxcursor-dev libxext-dev \
  libxinerama-dev libxrandr-dev libxrender-dev libglu1-mesa-dev mesa-common-dev
```

(webkit and curl are intentionally disabled in `CMakeLists.txt`, so those
packages are not needed.)

## Pro Tools

The AAX is built on macOS and Windows with the AAX SDK that JUCE includes, and the
installers put it in Pro Tools' plug-in folder. It isn't signed with PACE's
`wraptool` yet, so it loads in **Pro Tools Developer** only. The retail Pro Tools
skips unsigned plug-ins; signing needs a PACE developer account and Avid's AAX
approval (Pre-Drop's [release workflow](https://github.com/ZandersAudio/pre-drop/blob/main/.github/workflows/release.yml)
shows the steps).

In Pro Tools, Ducker is under **Dynamics** in an insert's plug-in menu, as a
real-time insert (not AudioSuite). Choose its key in the **key input** menu at the
top of the plug-in window; Pro Tools' key input is mono.

## Installing in Ableton (Windows)

1. Run `Ducker-Windows-v<version>-Setup.exe`, or copy `Ducker.vst3` into your
   VST3 folder, e.g. `C:\Program Files\Common Files\VST3`.
2. In Ableton: **Options → Preferences → Plug-Ins**, enable **VST3** and rescan.
3. Drop **Ducker** onto an audio track. It pumps on the beat straight away (Sync);
   for a sidechain, choose **KEY** and pick the key's track under the device's
   **Sidechain** section, **Audio From**.

## CI

`.github/workflows/build.yml` builds the **Windows** VST3 on pushes to `dev` /
`main` (not on pull requests: it rarely fails and takes the longest), runs the DSP
and preset tests (`ctest`), validates the plugin with **pluginval**, and uploads
the binary as a downloadable artifact. It also builds the Windows installer and
tries it out (a silent install with every part where hosts and Windows look for it,
a clean uninstall, then the VST3 alone), uploading it as `Ducker-Windows-Installer`. The AAX is built and installed
there too, but nothing loads it: pluginval doesn't test AAX. To build a PR on Windows before it merges,
start it by hand from the Actions tab (Build > Run workflow).

The test and performance workflows still run on every pull request as well as on
pushes: `.github/workflows/quality.yml` runs the audio thread under clang's
**RealtimeSanitizer** and a strict in-process pluginval on Linux,
`.github/workflows/perf.yml` times `processBlock` with **nanobench**, and the
SonarQube workflow below runs every unit test. The benchmark also builds the
commit before (a pull request's base, or the branch's previous tip on a push) and
times both on the same runner, failing at 1.5× the earlier commit; shared runners
differ too much between machines to compare against a stored result. Pushes to
`dev` / `main` also add to the long-term trend on `gh-pages`, which comments on a
jump but doesn't fail the run.

The Windows build matrix is Windows-only to conserve private-repo Actions minutes (macOS bills
at 10× per minute, Linux at 1×); cross-platform compilation and the DSP tests on
Linux are still covered by the SonarQube workflow below. macOS builds are
produced locally — see [Building](#building), which also packages the `.pkg`
installer attached to releases. Re-add the Linux/macOS legs to the matrix if the
repo goes public (unlimited free Actions).

`.github/workflows/sonarqube.yml` runs **SonarQube Cloud** static analysis over
the C++ in `Source/` and `Tests/` on pushes to `dev` and on pull requests. C/C++
can't use SonarQube's Automatic Analysis, so the job builds with a CMake
compilation database (`CMAKE_EXPORT_COMPILE_COMMANDS`) and feeds that to the
scanner. It also runs the unit tests under coverage instrumentation
(`-DDUCKER_ENABLE_COVERAGE=ON`) and converts the result with `gcovr --sonarqube`,
so SonarQube reports real line coverage for the DSP core. The project key and
organization live in `sonar-project.properties`; the
`SONAR_TOKEN` secret authenticates the upload. Following SonarQube's "Clean as
You Code" model, the Quality Gate is enforced on **pull requests**
(`sonar.qualitygate.wait=true`, so a red gate fails the check and can block the
merge), while pushes to `dev` publish analysis without failing CI — the first
branch analysis scores the whole existing codebase as "new code", which would
otherwise red-flag already-merged code.
