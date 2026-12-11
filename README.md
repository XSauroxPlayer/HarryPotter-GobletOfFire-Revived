# Harry Potter and the Goblet of Fire Revived

*[Leggi in italiano](README.it.md)*

[![Support me on Ko-fi](https://ko-fi.com/img/githubbutton_sm.svg)](https://ko-fi.com/xsauroxplayer)

![The Quidditch World Cup camp, 3D over the whole width, HUD in a 4:3 box](docs/screenshot.png)

**Harry Potter and the Goblet of Fire** (EA UK, 2005), the PC game on RenderWare, now runs on Windows 10 and 11
from a folder, at the monitor's resolution and on wide screens, in the five languages of the European DVD (Italian,
French, German, Spanish, Portuguese).

The game draws through Direct3D 9. This project gives it a `d3d9.dll` of its own, next to `gof_f.exe`: it loads
Windows' Direct3D 9 and changes what the game asks of it, keeps the game's registry settings in a file, and fixes
the game where it breaks on today's machines. The game's files stay unchanged.

## Play

1. Download `HarryPotter-GobletOfFire-Revived.zip` from the [Releases](../../releases) page and extract it.
2. Run `Harry Potter e il Calice di Fuoco\HarryPotterGobletOfFire.exe`, choose the language (texts and voices) and
   full screen or window, and press Play. "Don't ask again" starts the game at once next time; hold Shift while
   starting to see the choice again.

Nothing is installed: no registry key, nothing in AppData or Documents. Settings, saved games and the log stay in
the game's folder.

Controls: the arrow keys move, the other keys are the game's (Options menu). XInput pads (Xbox and compatible) work
in the menus and in the game; the title screen ("Press any key") wants a key of the keyboard, as in the original.

## What it fixes

- **Resolution and wide screens.** The game knew only 4:3 full screen modes. The port opens it in a borderless
  window at the monitor's resolution (or in a window of any size): the 3D widens to the sides (Hor+), and menus and
  HUD, laid out for 4:3, stay in a 4:3 box in the middle instead of being stretched (`ui=stretch` for the original
  look). No display mode change.
- **Crash and freeze during movies.** The game's stream reader (movies and sound) checks a stream's byte count and
  takes its data pointer without the lock its loading thread writes them under. On single core machines that hardly
  ever mattered; on today's processors the game crashed or froze now and then, mostly in the intro movies. The port
  runs that reader inside the lock.
- **Registry.** Settings, language and pad set-ups the game kept in the registry go to `registry.ini` next to it.
- **Saves.** The game saved under AppData; now in `Save\` in the game folder.
- **Language.** The language the launcher sets is the game's: the language menu the game showed at every start is
  gone.
- **Input.** Keyboard, mouse and XInput pads through the port's own DirectInput: nothing written to the registry,
  and the game sees an Xbox pad as the dual analog pad it knows.
- **Picture.** 60 frames a second with vsync, anisotropic filtering (16x), optional MSAA.

## Settings

`GoFRevived.ini`, next to the game:

| Key | Values |
| --- | --- |
| `[game] language` | `Italian`, `French`, `German`, `Spanish`, `Portuguese`, `auto` (Windows' language, else Italian) |
| `[display] mode` | `borderless` (the monitor's resolution) or `window` |
| `[display] width`, `height` | the window's inner size (0: 5/6 of the screen) |
| `[display] vsync` | 1 on, 0 off |
| `[display] max_fps` | the frame cap (0: none) |
| `[display] anisotropy` | 0, 2, 4, 8, 16 |
| `[display] antialiasing` | 0, 2, 4, 8 |
| `[display] ui` | `4:3` or `stretch` |
| `[launcher] ask` | 0: start the game without the choice |
| `[port] log` | `GoFRevived.log`: 0 off, 1 set-up and problems, 2 more |

## Building

Needs Visual Studio 2022 (C++ desktop), Python 3 with Pillow (for the test sheets) and 7-Zip. The game comes from
the European DVD's image (`cd_images\hpgof_ita.iso`) and an unprotected `gof_f.exe`: the DVD's exe is wrapped in
SecuROM 7, and the port works with the same program without it (PE time stamp `0x00564544`, MD5
`6e1b58dd4a5f7473f7e459d54d73e3a7`, `cd_images\crack\gof_f.exe`).

```
python tools\build.py          :: game\ from the DVD
build.bat                      :: d3d9.dll and the launcher, copied into game\
powershell -ExecutionPolicy Bypass -File tools\make_dist.ps1   :: dist\HarryPotter-GobletOfFire-Revived.zip
```

How the game works and what the port changes, address by address: [NOTES.md](NOTES.md).

## Testing

`tools\run_test.ps1` starts the game, sends input at given seconds, saves the frames it shows, closes it and
prints what happened, including a registry and AppData check. A test stays in the background, so the computer
stays usable: the game's window is never activated and stays behind the others, the game is silent, and the input
reaches the game through the port's own keyboard and pad. The player's `registry.ini` and saves are set aside
during the run. A new game up to the first level:

```
pwsh -File tools/run_test.ps1 -Seconds 200 -Frames 5 -Events "8:key:space 14:key:space 20:key:space 30:key:space 40:key:space 50:key:space 60:key:space 75:key:space 90:key:space 105:key:space 120:key:space 135:key:space 150:key:space 160:key:up:4000"
```

Environment variables read by `d3d9.dll`:

| Variable | Effect |
| --- | --- |
| `GOF_TEST_BACKGROUND=1` | the background test mode described above (`GOF_TEST_FULLSCREEN=1`: borderless over the monitor) |
| `GOF_TEST_MUTE=1` | silence the game's sound output (the test still logs whether it plays) |
| `GOF_INPUT=events` | the test's input (the `-Events` syntax, see `wrapper\src\test.c`) |
| `GOF_LOG_LEVEL=n` | log level, replaces `[port] log` (3: every file the game opens) |
| `GOF_FRAMES=s`, `GOF_FRAMES_DIR=folder` | save the picture the game shows every s seconds |
| `GOF_WATCHDOG=1` | when no frame comes for 3 seconds, log where the main thread is |
| `GOF_DRAWSTATS=1` | every 5 seconds, the draws of one frame with their vertex shaders and constants |

## License

The code in this repository is under the [MIT license](LICENSE). Harry Potter and the Goblet of Fire and its data
belong to their rights holders.

## Support

This project is free. If you find it useful, you can [buy me a coffee on Ko-fi](https://ko-fi.com/xsauroxplayer).
