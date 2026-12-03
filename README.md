# Ducker

A **ducker** audio plugin (VST3 / AU / AAX) built with [JUCE](https://juce.com).

Ducker turns your sound down whenever something else needs the space, and brings
it back up when it's done. It ducks while a **sidechain key** is over a threshold
(music under a voice, a bass out of the kick's way), or in time with the host's
tempo with **Sync**, the sidechain pump without any routing. A latching **DUCK**
key ducks by hand, like a radio desk's talkover. It works in Ableton Live, Logic,
FL Studio, Reaper or any VST3/AU host, and in Pro Tools (AAX; see
[Pro Tools](#pro-tools)).

The user manual is [`docs/manual/index.html`](docs/manual/index.html): open it
in a browser. It covers installing, every control with its range and default,
the lights and meters, routing the key in each DAW, presets and
troubleshooting. When you change a control or a default, update the manual in
the same pull request.

## Parameters

| Control       | Range (default)          | What it does |
|---------------|--------------------------|--------------|
| **Duck**      | on / off (off)           | The DUCK key: ducks for as long as it is down, whatever the source. |
| **Source**    | Key / Sync (Sync)        | What triggers the duck: the sidechain key, or the host's beat. |
| **Threshold** | -60 – 0 dB (-30 dB)      | How loud the key must be to duck (Key). It has to fall 3 dB under to let go. |
| **Rate**      | 1/1 – 1/16 (1/4)         | Sync's division of the beat. |
| **Depth**     | 0 – 60 dB (12 dB)        | How far the sound goes down. A change glides rather than steps. |
| **Attack**    | 0.1 – 500 ms (5 ms)      | How fast it goes down. In Sync, each beat holds the duck this long. |
| **Hold**      | 0 – 2000 ms (50 ms)      | How long it stays down once the key or the beat has gone. |
| **Release**   | 5 – 5000 ms (250 ms)     | How long it takes to come back up. |

The sidechain is a second input bus, mono or stereo (Pro Tools' key input is mono).
With none routed the key is silent: Key never ducks, while Sync and the DUCK key
still do. Sync follows the host's position while it plays; with the transport
stopped it keeps time on its own at the host's tempo (120 BPM in the standalone app).

## User interface

The editor uses the **Zanders Plugins Designs** rack look shared by every Zanders
plugin: a brushed-aluminium faceplate (black anodised in dark mode) with corner
screws and engraved legends. Top to bottom: the wordmark, the preset window and the
**Light / Dark / Auto** theme switch; an LED strip (**KEY** green = the key over the
threshold, **DCK** red = ducking, with the gain, **BPM** blue = a flash on each Sync
division, with the host's tempo) and the **PRESS / QUAKE** face keys; the window;
the **Depth** fader; the key's level meter lined up over the **Threshold** fader, and
the **Rate** fader; the **Source** keys (Key / Sync) and the latching **DUCK** key;
and the **Attack / Hold / Release** knobs. The fader the source isn't using sits
back.

The window moves as hard as Ducker ducks (`intensity = (gain dB / 48)^1.25`, plus a
jolt on each new duck that rings down), so a gentle duck barely stirs it and a deep
one shakes the whole faceplate. It has two faces:

- **The Press** (default): a hydraulic ram comes down on a bed of LED columns (the
  input's level, before the duck) as far as the sound is ducked, crushing them red;
  on a hard hit it bounces, throws sparks and shakes the plate.
- **Possessed** (QUAKE): an LED seismograph scribbles as wide as the duck is deep
  while the faceplate shakes, its screws spin loose, the name's letters rattle and
  the knobs and keys twitch.

The face is a property on the state tree (`face`), not a parameter: it is saved with
the project, but not in presets or automation. Auto follows the computer's dark-mode
setting; the theme choice is saved once per user and shared by every Zanders plugin.

Everything is drawn with native JUCE (`paint()` + a custom `LookAndFeel`). The
design-system parts live in the plugin-neutral [`Source/Zanders/`](Source/Zanders/)
module (shared with every Zanders plug-in); a 60 Hz timer reads the engine's
published duck, gain, input level, key level and beat to drive the window, the key
meter and the LEDs. The two UI fonts (Barlow Condensed + IBM Plex Mono, both OFL) are embedded as `BinaryData`:
see [`Fonts/`](Fonts/). The window is 360 × 664 and scales proportionally up to 2×.

## Presets

The black window in the header shows the preset in use. Its **‹ ›** arrows step
through the presets (Init, then A–Z, wrapping round); clicking the name opens the
**presets panel**: the library (a click loads a preset and keeps the panel open so
you can audition; a double-click loads it and closes the panel; **↑ / ↓** step), plus
**SAVE AS · UPDATE · DELETE** for the preset in use and **IMPORT · EXPORT · FOLDER**
for files.

A preset holds the sound: **Source, Threshold, Depth, Attack, Hold, Release** and
**Rate**. The DUCK key is the performance, so loading a preset never presses or
releases it. Presets are `.ducker` files in `~/Library/Audio/Presets/Zanders/Ducker`
on macOS (`%APPDATA%\Zanders\Ducker\Presets` on Windows); the name of the one in
use is saved with the DAW project. **Init** returns every setting to its default.

Ducker comes with six factory presets, written into the folder the first time
the presets are opened (one you delete stays deleted):

| Preset | Source | Depth | Attack | Hold | Release | For |
|---|---|---|---|---|---|---|
| **Voice Over** | Key, -36 dB | 9 dB | 20 ms | 400 ms | 900 ms | Music under a voice, waiting for the sentence to end |
| **Kick Duck** | Key, -20 dB | 18 dB | 1 ms | 10 ms | 140 ms | A bass keyed from the kick |
| **Sync Pump** | Sync, 1/4 | 30 dB | 2 ms | 0 ms | 320 ms | The pumping pad, no sidechain needed |
| **Eighth Chop** | Sync, 1/8 | 48 dB | 1 ms | 60 ms | 30 ms | A hard eighth-note chop |
| **Half-Time Swell** | Sync, 1/2 | 18 dB | 10 ms | 0 ms | 900 ms | A slow swell over every half note |
| **Gentle Duck** | Key, -30 dB | 4 dB | 30 ms | 100 ms | 600 ms | Just enough room for the key |

The preset code (`PresetManager`, `PresetWindow`, `PresetsPanel`) lives in the
shared [`Source/Zanders/`](Source/Zanders/) module; Ducker's factory set and
file type are in `DuckerAudioProcessor::presetConfig()`.

## How it works

One envelope, `duck`, from 0 (at rest) to 1 (all the way down), turns the sound
down by `duck × Depth` decibels. It rises over Attack while something holds it
down (the key over the threshold, a Sync pulse, or the DUCK key), stays down for
Hold once nothing does, then falls over Release. It moves in a straight line in
decibels, so the gain glides like a fader. The key's level is an instant peak
follower with a 30 ms decay. At rest the samples pass through untouched, with no
latency, and the gain's `exp()` is paid only while the envelope or Depth moves.
The DSP makes no allocations on the audio thread. See `Source/DuckerEngine.h`.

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
3. Drop **Ducker** onto an audio track. Press **Sync** for a tempo pump, or open
   the device's **Sidechain** section and pick the key's track under **Audio From**.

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
