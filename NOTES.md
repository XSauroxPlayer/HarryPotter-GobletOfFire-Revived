# Notes: Harry Potter and the Goblet of Fire (PC, EA UK 2005)

Addresses are of the unprotected `gof_f.exe` (PE time stamp `0x00564544`, image base `0x400000`, MD5
`6e1b58dd4a5f7473f7e459d54d73e3a7`); in that file, raw offset = RVA. `d3d9.dll` checks the time stamp and the base
before any patch, and each patch checks the original bytes first.

## The release

- European DVD (`hpgof_ita.iso`): the game is `0compressed.zip` (`data.big`, `movies.big`, `music.big`,
  `speech.big`, `gof_f.exe`, `MSVCR71.DLL`, `GofControls.exe`, `GofInput.dll`, `gof_icon.ico`).
- `gof_f.exe` on the DVD: SecuROM 7 (sections `stxt774`/`stxt371`, `.text` encrypted). The port needs the same
  program without it, dumped from memory with a rebuilt import table. Its import descriptors have
  OriginalFirstThunk 0: IAT hooks match the resolved addresses (`main.c` `hook_iat`).
- `GofControls.exe`/`GofInput.dll`: a separate pad set-up tool that writes to the registry. The game reads neither;
  the port's build leaves both out.
- Languages: `speech.big` has `audio\<Language>\` for Italian, French, German, Spanish, Portuguese (no English
  voices). The disc's language list is a resource in `data.big` (`05 00 00 00` then length-prefixed `French`,
  `German`, `Italian`, `Spanish`, `Portuguese_Portugal`, then `WIN32-DVD`).

## Engine

RenderWare (`_rwcseg`) on Direct3D 9, everything drawn with vertex shaders. Menus and HUD: EA's Apt (Flash), drawn
in pixels with an orthographic matrix in vertex shader constants c49..c52 (`c49 = [2/w, 0, 0, -1]`,
`c50 = [0, -2/h, 0, 1]`). Threads: main, plus the stream loaders (`CreateThread`/`_beginthreadex`).

## Registry (all in `registry.ini` through the port's `Reg*` hooks, A and W)

- `HKCU\Software\EA Games\Harry Potter and the Goblet of Fire\GameSettings` (DWORDs, FUN_00405f20; tries HKCU,
  then HKLM and copies, else creates): `Width` (0 = windowed, else full screen Width x Width*3/4), `BitDepth`,
  `ShadowLOD`, `MaxFarClip`, `ParticleRate`, `ParticleCullDistance`, `CullDistance`, `DisableFog`,
  `DisablePostPro`, `FilterFlip`, `MaxTextureSize`.
- `HKCU\Software\Electronic Arts\EAUK\Harry Potter and the Goblet of Fire\GameSettings` (strings, FUN_00405900):
  `PosX`, `PosY`, `SizeX`, `SizeY`, `Maximized`, `Minimized` (the window).
- `HKLM\SOFTWARE\Electronic Arts\Harry Potter and the Goblet of Fire\Language` (FUN_00425b40): `Italian`, `French`,
  `German`, `Spanish`, `Portuguese` (mapped to `Portuguese_Portugal`), copied into the language buffer at
  `0x75b468`.
- `HKCU\Software\EA Games\Harry Potter and the Goblet of Fire\Controllers` (W functions): one value per pad product
  GUID `{PIDVID-0000-0000-0000-504944564944}` = button order (`Tr Ci Cr Sq L2 R2 L1 R1 St Se L3 R3`, tokens decoded
  by FUN_0044f870; flags `!1..!4`, `!P`), and `[guid]` = the pad's name. The defaults (table at
  `0x75eb10..0x75edb8`) are written at every start.
- `HKLM\HARDWARE\DESCRIPTION\System\CentralProcessor\0` is read from Windows.

## Display

- WinMain FUN_00407b90, device set-up FUN_0048f6f0. Full screen flag `0x759774` starts at 1 (only the registry's
  `Width` matters then): the game would make an 800x600 full screen device. With 0 it opens a window
  (`GobletOfFireMainWndClass`, WS_OVERLAPPEDWINDOW at PosX/PosY/SizeX/SizeY) and a windowed device whose back buffer
  is `0x75f274` x `0x75f278` (640 x 480 in the exe); FUN_0048f6f0 also takes their ratio as the aspect
  (`0x75f26c`), so the 3D is Hor+ at any size.
- Apt variable `gWidescreenMode` (FUN_0044f070, `"0"`): set once, changing it to `"1"` changes nothing on PC.

## Saves

SHGetFolderPathA(CSIDL_LOCAL_APPDATA) at `0x453650` + `\Electronic Arts` (`0x730a54`) + `\Harry Potter and the
Goblet of Fire` (`0x730a2c`), then `_mkdir`. The game saves at the end of a level (autosave) or from the menus.

## Input

DirectInput8 (FUN_006282ac): EnumDevices(all), mouse 0x12, keyboard 0x13, joysticks 0x14..0x18;
SetCooperativeLevel(exclusive | foreground); keyboard GetDeviceState(256) (FUN_00628914); pads Poll +
GetDeviceState(DIJOYSTATE2) (FUN_006290e6), GetCapabilities and SetProperty(autocenter) in FUN_00628f77. The title
screen ("Press any key") reacts to the keyboard only.

## Port patches (`wrapper/src/main.c` `patch_exe`)

| Address | Original | Port |
| --- | --- | --- |
| `0x759774` | 1 (full screen) | 0: windowed device |
| `0x75f274`, `0x75f278` | 640, 480 | the window's size |
| `0x42e39f` | `call 0x425d20` (disc languages into the list at `0x92bed4`, count `0x92bed8`) | then only the chosen language is left: no language menu |
| `0x4c9852`, `0x6268d4` | `call 0x626239` (stream reader) | the reader inside the stream's lock |
| `0x730a54` | `\Electronic Arts` | empty |
| `0x730a2c` | `\Harry Potter and the Goblet of Fire` | `\Save` |

Plus IAT hooks: `SHGetFolderPathA` returns the game folder; `CreateWindowExA`/`RegisterClassA` (display.c: borderless
or framed window, black background, the exe's icon); `DirectInput8Create` (dinput8.c); the registry functions
(registry.c). `d3d9.c`: windowed presentation, vsync, MSAA, anisotropic filtering, frame cap, and `[display] ui=4:3`
(c49 scaled by `(4/3) / (w/h)`, so the 2D sits in a 4:3 box).

## The stream race (fixed)

FUN_00626239 (streams with the `STRM` magic: movies, sound) reads a stream handle's byte count (`+8`) and, if not
0, its packet pointer (`+0xc`), outside the critical section at `STRM+8`. The loading thread (FUN_00625ae0) adds to
the count and then sets the pointer under that lock. Between the two the reader sees a count with a null or stale
pointer: an access violation at `0x62626b` or an endless loop at `0x6262bd`, now and then, mostly during movies.
Pinning the game's threads to one core also avoided it, but halved the frame rate at times; taking the lock around
the reader is the fix.

## apphelp over our CreateDevice hook (fixed)

The game calls `Direct3DCreate9` twice. Our `d3d9.dll` hooks `IDirect3D9::CreateDevice` (vtable slot 16, shared by
both objects) on the first. On the first runs of a fresh copy of the game (a new folder, e.g. the zip just
extracted), Windows' `apphelp.dll` hooks the same slot in between and keeps ours as its original. The second
`hook_slot` then took apphelp's function as our "real" one: the two called each other until a stack overflow
(`0xC00000FD` in `d3d9.dll`), or the game gave up and quit, ~4 s in. Folders that had run the game before never
showed it, so tests in `game\` missed it. `hook_slot` now keeps the first real function and only puts ours back in
front (log: `slot 16 hooked over ours by apphelp.dll+81320: ours back`).

## Known limits

- With `ui=4:3`, full screen 2D drawn by the front end (e.g. the black backdrop of the title fade, about a second)
  covers only the 4:3 box.
- Saves at the end of a level are not covered by the background tests yet.
