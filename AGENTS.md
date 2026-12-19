# AGENTS.md

Guidance for AI coding agents working on MultiWav Player. Read [README.md](README.md) first for what the program does.

## Project in one paragraph

A small native Windows (x64) player for multi-track WAV files from field recorders (Zoom F6/F8, Sound Devices MixPre/8-series...). Win32 + Direct3D 11 + Dear ImGui for the UI, miniaudio for audio output, dr_wav for decoding. One `.exe`, no DLLs, built with CMake and MSVC. Installer made with Inno Setup.

## Non-negotiable rules

1. **Never write to the WAV file.** It is opened with `GENERIC_READ` and mapped `PAGE_READONLY`. Do not add any code path that opens it for writing, not even "just metadata".
2. **The program writes no files at all**: no session, settings, cache, log or `imgui.ini` (`io.IniFilename = NULL` must stay). Everything the user changes (gain, mute, solo, view) lives in memory only.
3. **Opening must stay instant**: only headers/metadata chunks are read when opening. Anything that reads the audio data runs in a background thread (see `WaveformOverview`).
4. **No disk access, locks or allocations in the audio callback** (`AudioPlayer::MixToStereo`). It only reads the ring buffer and the `TrackControl` atomics.
5. **Gain never modifies audio data**: it is applied in the mixer and when drawing (waveform and dB scale use the same `gainDecibels` value as the audio thread).

## Code style (the owner is strict about it)

- **C++11 maximum** unless truly unavoidable. No `auto`, no lambdas, no range-based `for`, no templates beyond the standard library.
- **Plain indexed `for` loops** (`for (int trackIndex = 0; trackIndex < count; trackIndex++)`).
- Write `== false` instead of `!` (e.g. `if (fileIsOpen == false)`).
- **Explicit, descriptive names**: `trackIndex`, `framesToRead`, `gainDecibels`, not `i`, `n`, `g`.
- Braces on their own line, 4-space indentation, one statement per line, match the surrounding code.
- Comments only when they explain something the code cannot show (a constraint, a format detail, a reason). No comments that narrate the next line.
- **Few files.** Add to an existing class when it fits; create a new file only for a genuinely new responsibility.
- Keep `/W4` clean on project sources (third-party warnings are silenced locally, see `AudioPlayer.cpp`).

## Architecture

| File | Responsibility |
|---|---|
| `src/main.cpp` | Window, D3D11 device, ImGui init, main loop, drag and drop, command line |
| `src/PlayerWindow.*` | All UI: top bar, track strips (fader, meter, M/S, info), dB scale, waveforms, info window |
| `src/WavFile.*` | Read-only memory mapping, format, chunk list, BEXT / iXML / LIST-INFO metadata, track names |
| `src/AudioPlayer.*` | miniaudio device, reader thread + ring buffer, mixer (gain smoothing, mute/solo, meters), transport |
| `src/WaveformOverview.*` | Background min/max scan used to draw waveforms |
| `resources/app.rc`, `app.ico` | Icon and version information |
| `installer/MultiWavPlayer.iss` | Inno Setup script |

Threads: UI thread, reader thread (decodes ahead), audio thread (miniaudio callback), waveform scan thread. Shared state between threads is `std::atomic` only.

## Building

CMake may not be on PATH; Visual Studio bundles it:

```powershell
$cmake = "C:\Program Files\Microsoft Visual Studio\18\Enterprise\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
& $cmake -S . -B build -A x64          # first time only (downloads dependencies)
& $cmake --build build --config Release
& "$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe" installer\MultiWavPlayer.iss
```

If the build fails to write `build\Release\MultiWavPlayer.exe`, the player is probably running from that folder: ask the user to close it (do not kill it without asking).

## Releasing a new version

Update the version in **both** places, then rebuild the program and the installer:

- `resources/app.rc`: `FILEVERSION`, `PRODUCTVERSION`, `FileVersion`, `ProductVersion`
- `installer/MultiWavPlayer.iss`: `AppVersion`

## Testing

- There is no automated test suite. Build, then open a real multi-track file (the owner keeps samples in `sample_wav_files/`, which is git-ignored).
- Check: instant open, track names from iXML, waveforms fill in, play/stop, faders, mute/solo, info window, date in the top bar.
- Verify the file is untouched: compare `Get-FileHash` before and after a session.
- Field recorder files to keep in mind: 32-bit float, RF64 (> 4 GB), iXML `INTERLEAVE_INDEX` different from `CHANNEL_INDEX`, empty iXML fields, vendor lines in the BEXT description (`zTAKE=`, `sSCENE=`).
