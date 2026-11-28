# Tegu Media Player

A fast plugin-based media player for Windows.

## Leading "Features"

- Quick startup times.
- Quick seeking that doesn't break playback.
- Seamless looping.

## Using it

Open a file by passing it on the command line, dropping it on the window, or pressing Ctrl+O.

| Input                      | Action                                       |
| -------------------------- | -------------------------------------------- |
| Space                      | Play or pause                                |
| Left, Right                | Seek back or forward by the short seek step  |
| Ctrl+Left, Ctrl+Right      | Seek back or forward by the long seek step   |
| Home                       | Go to the start                              |
| Period, comma              | Pause and show the next or previous frame    |
| Up, Down, mouse wheel      | Volume up or down by the volume step         |
| Left, Right on the meter   | Volume up or down by 1%                      |
| Arrows, wheel on seek bar  | Seek back or forward by the short seek step  |
| Arrows, wheel on speed     | Speed down or up by 0.05                     |
| M                          | Mute                                         |
| L                          | Repeat off, the playlist, or the file        |
| S                          | Shuffle                                      |
| N, P                       | Next or previous file in the playlist        |
| Page Down, Page Up         | Next or previous sub-track                   |
| A                          | Next audio track                             |
| F, Alt+Enter, double-click | Fullscreen                                   |
| Escape                     | Leave fullscreen                             |
| Ctrl+O                     | Open a file                                  |
| Ctrl+L                     | Show or hide the playlist                    |
| Ctrl+S                     | Save the playlist                            |
| Ctrl+I                     | Media information                            |
| Ctrl+J                     | Codec information                            |

HDR video plays in HDR.

Audio exports to WAV, AIFF, FLAC, Apple Lossless, WavPack, MP3, Ogg Vorbis, Opus and AAC, including the audio of files that plugins play.

The player opens and saves M3U, M3U8 and XSPF playlists. Repeating a file has no gap at the loop.

Tegu Media Player doesn't run on Wine or ReactOS.

## Plugins

Plugins play every format. A plugin is a DLL in the `plugins` folder next to
`tegumediaplayer.exe`, and `include/tegu/plugin.h` describes how to write one. When more than one
plugin can open a file, the player asks which one to use.

Visualizer plugins draw pictures from the audio in place of the cover art while a file without video
plays. Audio > Visualizer chooses one.

### FFmpeg

The FFmpeg plugin plays the audio and video formats FFmpeg reads, and tries any file no other plugin
claims.

### Organya

The Organya plugin plays Studio Pixel's `.org` format.

### MIDI

The MIDI plugin plays standard MIDI files and RIFF RMID files as the Microsoft GS Wavetable Synth of
Windows plays them.

With repeat on, a song loops from the first control change 111, as RPG Maker writes it, or from a
marker named `loopStart`, to a marker named `loopEnd`. Without those, the whole song repeats.

### OpenMPT

The OpenMPT plugin plays tracker modules, such as `.mod`, `.xm`, `.it` and `.s3m` files, with
libopenmpt. A module with several songs shows them as sub-tracks.

### VGM

The VGM plugin plays the sound chip logs of video games, such as `.vgm`, `.vgz`, `.s98`, `.dro` and
`.gym` files, with libvgm.

### PMD

The PMD plugin plays `.m`, `.m2` and `.mz` songs of Professional Music Driver by Masahiro Kajihara.

Their drums need the YM2608's rhythm samples, which don't come with the player. Put either
`ym2608_adpcm_rom.bin` or the six 44.1 kHz mono 16-bit files `2608_bd.wav`, `2608_sd.wav`,
`2608_top.wav`, `2608_hh.wav`, `2608_tom.wav` and `2608_rim.wav` beside the song, in a
`pmd-samples` folder in the `plugins` folder, or in the folder the plugin's settings name. The PCM
banks a song names come from its own folder or from that folder.

## File associations

`tools/register_file_types.ps1` registers the player in `dist` with Windows, so it shows up under
Open with. `-AllUsers` registers it for all users, which Settings needs to list it under Default
apps. `-ReplaceVlc` moves file types that open in VLC over to Tegu Media Player, and `-Unregister`
removes what the script added.

From an elevated PowerShell:

```powershell
.\tools\register_file_types.ps1 -AllUsers
```

Then from a normal one:

```powershell
.\tools\register_file_types.ps1 -ReplaceVlc
```

## Building

You need Visual Studio 2022 with the C++ workload, CMake 3.25 or newer, and Ninja.

The FFmpeg plugin builds with the newest FFmpeg release build (LGPL, shared DLLs). Fetch it into
`third_party/ffmpeg`:

```powershell
.\tools\fetch_ffmpeg.ps1
```

Then build from a Visual Studio developer prompt:

```powershell
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build
```

The first configure downloads nlohmann/json and pugixml, so it needs a network connection.

The version lives in `version.txt`.

## Distribution build

The `dist` preset puts an optimized build of the player, the plugins that come with it and the
license notices into the `dist` folder. It runs on 64-bit Windows 10 version 1703
or later and on Windows 11 without installing anything. The build also makes
`tegumediaplayer-<version>.zip` in the build folder, which holds the same files.

```powershell
cmake --preset dist
cmake --build --preset dist
```

## Plugin SDK

The `sdk` preset puts the plugin SDK into the `dist-sdk` folder, with its own `README.md` on how to
build a plugin, and into zips in `build\sdk`.

```powershell
cmake --preset sdk
cmake --build --preset sdk
```

## Tests

```powershell
ctest --test-dir build --output-on-failure
```

To run them as on a busy machine, set `TEGU_TEST_START_DELAY_MS` to delay the start of each plugin
process and `TEGU_TEST_PAUSE_MS` to stall the test plugins once a second, both in milliseconds.

The `asan` preset builds and runs them with AddressSanitizer:

```powershell
cmake --preset asan
cmake --build --preset asan
ctest --preset asan
```

## Seek benchmark

`tegu_seek_bench` reports how long opening and seeking a file take, and whether frame steps and
repeat play what they should.

```powershell
.\build\tegu_seek_bench.exe movie.mkv
```

With `--snapshot <seconds> <file.png>` it writes the frame at that time to a PNG file instead, and
with `--view <file.png> res\app.ico` it writes what the window shows. With `--memory` it reports
the memory it uses.

`tools/make_test_clips.ps1` makes short clips to try it on in `build\test_clips`.

```powershell
.\tools\make_test_clips.ps1
```

## License

Tegu Media Player and its plugin SDK are under the MIT License, whose text is in `LICENSE`.

## License notices

Tegu Media Player uses JSON for Modern C++ (https://github.com/nlohmann/json) under the MIT
License, whose text ships as `licenses/nlohmann-json.txt`.

Tegu Media Player uses pugixml (https://pugixml.org) under the MIT License, whose text ships as
`licenses/pugixml.txt`.

Tegu Media Player uses libmysofa (https://github.com/hoene/libmysofa) by Symonics GmbH and Christian
Hoene under the BSD 3-Clause License, whose text ships as `licenses/libmysofa.txt`. libmysofa
includes kdtree by John Tsiombikas under the BSD 3-Clause License, whose text ships as
`licenses/kdtree.txt`.

Tegu Media Player uses PFFFT (https://github.com/marton78/pffft) by Julien Pommier, Hayati Ayguen
and Dario Mambro, which is based on FFTPACK by the University Corporation for Atmospheric Research,
under a BSD-style license whose text ships as `licenses/pffft.txt`.

Tegu Media Player and its VGM plugin use zlib by Jean-loup Gailly and Mark Adler under the zlib
License, whose text ships as `licenses/zlib.txt`.

Tegu Media Player comes with the Neumann KU 100 HRTF set measured by Benjamin Bernschütz at TH Köln
(https://doi.org/10.5281/zenodo.3928297), unchanged, under Creative Commons Attribution-ShareAlike
3.0, whose terms and attribution ship as `licenses/th-koeln-ku100.txt`.

The FFmpeg plugin uses FFmpeg (https://ffmpeg.org) under the GNU Lesser General Public License
version 3 or later, whose text ships as `licenses/FFmpeg.txt`. FFmpeg is linked as separate DLLs in
`plugins/ffmpeg`, which you can replace with your own build. The FFmpeg source code is available
from https://ffmpeg.org/download.html, and the builds the fetch script downloads come from
https://github.com/BtbN/FFmpeg-Builds.

The OpenMPT plugin uses libopenmpt (https://lib.openmpt.org/libopenmpt/) by the OpenMPT Project
Developers and Contributors under the BSD 3-Clause License, whose text ships as
`licenses/libopenmpt.txt`. libopenmpt includes miniz under the MIT License, whose text ships as
`licenses/miniz.txt`, minimp3 under CC0, and stb_vorbis in the public domain.

The PMD plugin uses the PMD driver of foo_input_pmd by Peter Stuer
(https://github.com/stuerp/foo_input_pmd), which is based on PMDWin by C60 and Masahiro Kajihara,
under the MIT License, whose text ships as `licenses/pmd-engine.txt`. It uses ymfm by Aaron Giles
(https://github.com/aaronsgiles/ymfm) under the BSD 3-Clause License, whose text ships as
`licenses/ymfm.txt`.
