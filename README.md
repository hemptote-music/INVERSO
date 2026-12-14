# INVERSO — reverse reverb for vocals

by HEMPTOTE · VST3 (Mac/Windows) and AU (Mac)

INVERSO listens to the vocal on its channel, then builds a true reverse reverb offline
(reverse → reverb → reverse). Each word gets a swell that grows into it, and the
swell fills the gaps between words. The result plays back in sync with your song,
with **zero latency**. You can see the vocal and the reverse reverb together in the
waveform view.

## How to use it

1. Put INVERSO on the vocal track (as an insert, not on a return).
2. Press **CAPTURE**, then press play in your DAW. Let the whole vocal part play.
   While it captures, you hear the dry vocal only.
3. Stop the transport (or press **STOP**). INVERSO builds the reverse reverb in a few seconds.
4. Press play: the swells play in time. Turn the knobs and the reverb is rebuilt automatically.

If you edit, move or replace the vocal, or change the tempo, press **CAPTURE AGAIN**.
The capture is saved as FLAC in your user folder, so it is still there when you reopen
the project:

- Mac: `~/Library/Application Support/HEMPTOTE/INVERSO/Captures`
- Windows: `%APPDATA%\HEMPTOTE\INVERSO\Captures`

The maximum capture length is 8 minutes.

## Controls

| Section | Knob | What it does |
|---|---|---|
| Reverb | **Decay** | How long the reverb lasts, so how early each swell starts before its word |
| | **Gap** | Short silence between the end of the swell and the word (pre-delay) |
| | **Damping** | How fast the highs die compared to the lows |
| | **Low Cut / High Cut** | Tone of the reverb |
| | **Width** | 0 = mono, 100 % = wide stereo |
| Fill the gaps | **Duck** | Lowers the swell while the voice sings, so it mostly fills the spaces between words |
| | **Release** | How fast the swell comes back after the voice stops |
| Mix | **Dry / Reverse** | Levels of the original voice and the reverse reverb |

In the waveform view, use the mouse wheel to zoom, drag to scroll, and double-click (or press FIT) to see everything.
**FOLLOW** keeps the playhead in view.

## Building

You need CMake 3.22+ and a C++17 compiler (Xcode on Mac, Visual Studio 2022 on Windows).
JUCE 8 is downloaded automatically.

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --target Inverso_VST3
```

On Mac, also build `Inverso_AU`. For a universal Mac build, add
`-DCMAKE_OSX_ARCHITECTURES="arm64;x86_64"`.
The plugin ends up in `build/Inverso_artefacts/Release/`.

**Without installing anything:** push this folder to a GitHub repository. The workflow in
`.github/workflows/build.yml` builds the Mac (VST3 + AU) and Windows (VST3) versions.
Download them from the run's *Artifacts* section.

Install locations:

- Mac VST3: `~/Library/Audio/Plug-Ins/VST3`
- Mac AU: `~/Library/Audio/Plug-Ins/Components`
- Windows VST3: `C:\Program Files\Common Files\VST3`

The Mac build is not notarized. If macOS blocks it, run
`xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/VST3/INVERSO.vst3`
(and the same for the `.component`).
Before selling it, sign and notarize it with an Apple Developer ID.

Tests: `cmake -S . -B build -DINVERSO_BUILD_TESTS=ON`, then run `InversoTests` and `InversoHostTest`.

## Licence note

INVERSO is built with JUCE 8. Check the JUCE licence terms (juce.com) before you sell it.
