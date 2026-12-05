Sturmovik - a reimplementation of the DOS flight sim "Su-25 Stormovik" (EA, 1990)
=================================================================================

This project was built almost entirely by an AI (Anthropic's Claude), directed
and briefly play-tested by the repository owner. It has NOT yet been
thoroughly play-tested by humans, so expect bugs; README-project.md has the
details, and bug reports are welcome on the project page.

This package contains only the program. You need the original game's files.

1. Copy the files of your original Su-25 Stormovik installation (SU25.EXE and
   SU25.0 .. SU25.6) into the su25/ folder next to the program.
   (Or put them anywhere and start with:  ./sturmovik --data /path/to/su25)
   The AppImage is the same program as one file: put the su25 folder with the
   game files next to the .AppImage file instead.

2. Run it:   ./sturmovik
   Add --modern for higher resolution, widescreen, a longer view distance and
   smoother frames (README-project.md, "Modern display", lists every option).

In flight, F12 shows the keys. Alt+Enter switches between a window and
fullscreen. Gamepads and flight sticks work; controls can be
changed in ~/.config/sturmovik/settings.ini, which is written on the first run.
Saves are kept in ~/.config/sturmovik/su25.cfg.

Steam Deck: add the program (or the AppImage) to Steam with "Add a Non-Steam
Game"; in Gaming Mode it starts full screen by itself (README-project.md,
"Steam Deck", has the steps). The steam/ folder has artwork for the library
entry: right-click it, Manage > Set custom artwork; steam/icon.png is the icon
(Properties, the square next to the name).

Requirements: Linux x86_64 with glibc 2.35 or newer (Ubuntu 22.04, Debian 12,
Fedora 36 or later), X11 or Wayland, and ALSA/PulseAudio/PipeWire for sound.
SDL3 is built in.

Setup: ./sturmovik-setup (AppImage: add --setup) opens a screen
to choose the mods (extras the original game does not have), then plays.

Custom missions (a mod, off by default): mission files in the missions folder
next to su25.cfg get their own page after the mission list; examples are in
missions-examples/. "sturmovik --mission-editor" opens the mission editor in
your browser (served by the game, on this computer only), with the map from
your game files; it saves into the missions folder.
README-project.md, "Mods", has the details.

Sturmovik is free software under the GNU GPL, version 3 or later
(licenses/LICENSE). Bundled libraries: licenses/.
Project page: https://github.com/paran01d/sturmovik
