# Tegu Media Player plugin SDK

Tegu Media Player plays every format through plugin DLLs. This SDK holds what you need to build a
plugin and try it out.

## What's in this folder

- `bin` holds the player, which loads the plugins in `bin\plugins`. The SDK without the player has
  no `bin` folder.
- `include\tegu\plugin.h` is the plugin interface, with its documentation. It builds on `abi.h`, the
  functions between the player and a DLL, `message.h`, the messages they send each other, and
  `layouts.h`, the channel layouts the player names.
- `cmake` holds the CMake package `tegu`.
- `template` is a small plugin project to start from.

## Requirements

- 64-bit Windows 10 version 1703 or later, or Windows 11.
- Visual Studio 2022 with the "Desktop development with C++" workload.

Run the commands below in the "x64 Native Tools Command Prompt for VS 2022".

## Build the template

```
cd template
cmake --preset release
cmake --build --preset release
```

This builds `template\build\release\my_plugin.dll` and copies it into `bin\plugins`. Write a file
named `test.tone` that holds `TONE 440 2`, and open it with `bin\tegumediaplayer.exe` to hear two
seconds of a 440 Hz tone.

With the SDK without the player, point the builds at the `plugins` folder of a player you have:

```
cmake --preset release -DTEGU_PLUGINS_DIR=C:/path/to/tegumediaplayer/plugins
```

The player finds new plugins when it starts, and it keeps their DLLs open while it runs. Close it
before you build, and start it again to try the new build.

The `debug` preset builds a DLL that needs Visual Studio's debug runtime. Use the `release` preset
for a DLL you give to others.

## Start your own plugin

Copy the `template` folder, and rename the target in `CMakeLists.txt` and the display name, the first
argument of `TEGU_DEFINE_PLUGIN`, in `plugin.cpp`. If the copy lives outside the SDK folder, point
CMake at the SDK:

```
cmake --preset release -Dtegu_DIR=C:/path/to/tegumediaplayer-sdk/cmake
```

A plugin that needs a later SDK can ask for one, such as `find_package(tegu 1.2 REQUIRED CONFIG)`.

## What a plugin can do

A plugin names itself with `TEGU_DEFINE_PLUGIN` and declares each of its roles with a macro of its
own. One DLL may have several roles.

- Play files, declared with `TEGU_PLAYS_FILES`. It plays audio and video, with video frames in
  memory or drawn with Direct3D 11.
- Repeat a file from its own loop point without a gap.
- Offer audio tracks with names and languages, and sub-tracks with their own names, artists and
  cover art.
- Give tags, cover art and chapters.
- Correct the length of a file while it plays.
- Have settings, with `TEGU_DEFINE_SETTINGS`.
- Draw pictures with Direct3D 11 from the audio that plays, as a visualizer declared with
  `TEGU_VISUALIZER`.
- Write the files of formats it names for the player's export, as an encoder declared with
  `TEGU_ENCODES`.

## Give a plugin to others

Send the DLL from your release build. Others put it in the `plugins` folder next to their
`tegumediaplayer.exe`. A plugin that comes with DLLs of its own goes in a folder of its name in the
`plugins` folder, such as `plugins\my_plugin\my_plugin.dll`, with those DLLs beside it. A plugin DLL
must be 64-bit. A plugin built with an older or newer SDK still
works with the player, which leaves out only what one side doesn't know.

The SDK has the version of the player it comes with. A new minor version only adds to the plugin
interface, and a new major version may change it, so a plugin keeps working with later minor
versions of the major version it was built for. Before version 1.0, a minor version may still change
the interface, and its release notes say so.
