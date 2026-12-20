# MultiWav Player

A small, fast Windows player for **multi-track (polyphonic) WAV files**, the kind written by field recorders such as the Zoom F6 / F8 and Sound Devices MixPre / 8-series.

![](screenshot.png)

## Who is it for?

- **Sound recordists** who want to quickly listen to their tracks after a take or at the end of the day: open the file, solo the boom, mute the mix tracks, bring up a quiet lav, without starting a DAW.
- **Editors and assistants** who need more information about the tracks they received: track names, scene / take, start timecode, frame rate, recording date, recorder model and settings, all read from the BWF and iXML metadata.

## Features

- **Instant opening**, whatever the file size: the file is memory-mapped, nothing is loaded or copied. Waveforms fill in from a background scan while you can already play.
- **Read-only, always**: the WAV file is opened and mapped read-only, so it cannot be modified. No session, cache or settings file is written anywhere.
- **One row per track**, with:
  - a vertical **gain fader** (0 dB in the middle: silence to 0 dB on the lower half, 0 to +64 dB on the upper half),
  - a **level meter**, using the same scale as the waveform (linear or dB),
  - **Mute** and **Solo** buttons,
  - a discreet **dB scale** showing the levels in the original file (dBFS); it follows the fader, so you can always read the real recorded level,
  - the **waveform**, in **linear** view (default) or **dB** view (quiet sounds clearly visible, ideal for 32-bit float recordings); it follows the fader, and a small red dot on the top or bottom edge marks where the signal would clip,
  - an **info button** showing all the metadata of the track and the file.
- **Track names** from the iXML chunk (e.g. `Boom`, `Lav 1`), correctly mapped even when some recorder inputs were not recorded.
- **Recording date and time** shown in the top bar.
- **Metadata window**: BEXT (originator, date, time reference converted to timecode, drop-frame aware, UMID, loudness, coding history), BEXT description lines (`zTAKE`, `sSCENE`, ...), every iXML field, LIST INFO, and the list of chunks in the file.
- Supports 16 / 24 / 32-bit integer and 32-bit float WAV, Broadcast WAV and RF64 (files larger than 4 GB), up to 64 tracks.
- A single small `.exe` (about 1 MB) with no dependencies.

## Usage

| Action | How |
|---|---|
| Open a file | **Open...** button, drag and drop on the window, or on the `.exe`, or "Open with" in Explorer |
| Play / Stop | **Play/Stop** button or **Space** |
| Move the play position | Click on a waveform |
| Gain | Drag the fader, or mouse wheel (1 dB steps, Shift for 0.1 dB). Double-click resets to 0 dB |
| Mute / Solo | **M** / **S** buttons. Mute always wins; when any track is soloed, only soloed tracks are heard |
| Waveform view | **Linear** (default) / **dB** buttons in the top bar (dB view: 0 dBFS at the edge, -60 dBFS at the center line) |
| Track and file information | **(i)** button under M / S. Close with the **x** or Escape |

All tracks are mixed in mono to both speakers. Fader, mute and solo settings are not saved: every file opens at 0 dB.

## Installing

Run `MultiWavPlayer-Setup-<version>.exe`. It installs for the current user (no administrator rights needed), adds a Start menu shortcut and optionally a desktop shortcut and an "Open with" entry for `.wav`, `.bwf` and `.rf64` files (your default player is not changed). It can be removed from Windows Settings > Apps.

The installer is not code-signed: Windows SmartScreen may show a warning the first time, choose **More info** then **Run anyway**.

## Building from source

Requirements: Windows 10 or 11, Visual Studio 2022 or later with the **Desktop development with C++** workload (it includes CMake), and an internet connection for the first configure (the libraries are downloaded at fixed versions).

```powershell
cmake -S . -B build -A x64
cmake --build build --config Release
```

The program is built to `build\Release\MultiWavPlayer.exe`. You can also open the folder directly in Visual Studio (**File > Open > Folder**).

If `cmake` is not recognized, use the copy bundled with Visual Studio from the **Developer PowerShell for VS**, or add its folder to your PATH:
`C:\Program Files\Microsoft Visual Studio\<version>\<edition>\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin`

To build the installer, install [Inno Setup 6](https://jrsoftware.org/isinfo.php) (`winget install JRSoftware.InnoSetup`), build the Release configuration, then:

```powershell
& "$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe" installer\MultiWavPlayer.iss
```

The setup file is written to `installer\Output\`.

## How it works

| File | Role |
|---|---|
| `src/main.cpp` | Window, Direct3D 11 and Dear ImGui setup |
| `src/PlayerWindow.*` | The user interface |
| `src/WavFile.*` | Read-only memory mapping, WAV format, BWF / iXML / LIST metadata |
| `src/AudioPlayer.*` | Playback: a reader thread decodes ahead into a ring buffer, the audio thread mixes with gain / mute / solo |
| `src/WaveformOverview.*` | Background scan building the min/max data used to draw the waveforms |
| `installer/MultiWavPlayer.iss` | Inno Setup installer script |

The code deliberately stays simple: C++11, plain loops, no lambdas, explicit names.

## Developers

MultiWav Player was designed and directed by Guillaume Elias, and the code was written by **Claude**, an AI model made by Anthropic, working as a coding agent under his guidance. As with any software, please keep backups of your recordings (the player itself opens them read-only and never modifies them).

Contributions are welcome. If you use an AI coding agent, point it to [AGENTS.md](AGENTS.md), which describes the project's rules and conventions.

## Third-party libraries

- [Dear ImGui](https://github.com/ocornut/imgui) (MIT): user interface
- [miniaudio](https://github.com/mackron/miniaudio) (MIT-0 / public domain): audio output
- [dr_wav](https://github.com/mackron/dr_libs) (MIT-0 / public domain): WAV decoding

## License

MultiWav Player is free software: you can redistribute it and/or modify it under the terms of the **GNU Lesser General Public License version 3** ([LICENSE](LICENSE)), which is a set of additional permissions on top of the **GNU General Public License version 3** ([COPYING](COPYING)).

This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
