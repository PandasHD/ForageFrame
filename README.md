# ForageFrame

*Smooth frames, no frame.* A small mod for Forager that keeps the game at a steady 60 FPS on any monitor and adds a borderless window mode. (Files and settings inside are named `ForagerFix`.)

An unofficial fix for **Forager** (Steam, Windows):

- **Smooth 60 FPS on any monitor** (also 120/144/165/240 Hz), without the stutter of the game's own vsync.
- An optional **30 FPS** mode that does **not** slow the game down.
- A **borderless** fullscreen mode: no resolution change, instant Alt+Tab.
- Both options are in the game's own **Options** menu, in all 13 languages of the game.

It does not change any game file, so it works together with other mods and translations (for example the Polish translation and the co-op mod) and can be removed at any time.

## Install
1. Download the latest release package and unzip it anywhere.
2. Close the game.
3. Double-click **`Install.bat`**.
4. Start the game from Steam as usual.

The installer finds the game through your Steam libraries. If it cannot, run in PowerShell:
`install\install.ps1 -GameDir "path\to\steamapps\common\Forager"`

It adds only two files to the game folder: `winmm.dll` (the mod) and `ForagerFix.ini` (settings). It does **not** change `data.win`, `Forager.exe`, the language files, other mods or your saves. If files with these names are already there, it first copies them to `ForagerFix_backup\<date>`. Installing again (for example a newer version) keeps your settings and only adds new sections that are missing.

## Uninstall
Close the game and double-click **`Uninstall.bat`**. Your settings and logs are moved to `ForagerFix_backup\<date>_uninstall`. If another `winmm.dll` was there before the mod, it is put back. A game set to *borderless* simply uses the game's normal fullscreen again.

## In-game options
Open **Options** in the game:

| Option | Values | What it does |
|---|---|---|
| **fullscreen** | yes / no / **borderless** | *yes* = the game's original fullscreen, *no* = normal window, *borderless* = borderless window over the whole monitor (recommended). |
| **fps limit** | **60** / 30 | Frames shown per second. The game always runs at normal speed. |

The option names follow the game language (for example Polish: *Pełny ekran: Tak / Nie / Bez ramki*, *Limit FPS: 60 / 30*). The choice is remembered after a restart and usually works at once (see [Limitations](#limitations)).

## Shortcuts
- **Ctrl+F9**: switch 60 ↔ 30 FPS. The new value is shown for 2 seconds in the window title (when the window has a title bar).
- **F11**: while *fullscreen* is *borderless*, switch borderless ↔ normal window (for example to look at the desktop).

## 60 or 30 FPS
Forager updates the game world 60 times per second, one step per frame. On a monitor that is not 60 Hz, frames arrive unevenly and the game stutters even though the counter shows 60.
- **60 (recommended):** the mod turns off the game's vsync and paces frames itself, exactly 16.7 ms apart.
- **30:** the game still runs 60 steps per second (it does **not** slow down, co-op works the same), but only every second frame is shown, exactly 33.3 ms apart. The game still draws both frames, so this mode does not make the game lighter for your PC; it only gives a calmer, even picture.
- **The game's FPS counter** (Options → *Show FPS*) shows the frames really on screen: 60 in mode 60, about 30 in mode 30. The game colors 30 or less red; that is expected in mode 30.

Measured in the game on a 240 Hz monitor (5-second windows, without loading screens):

| Setting | Frames shown / s | Game steps / s | Frame time (min–max) |
|---|---|---|---|
| Game without the fix (game vsync) | 60 | 60 | 12.4–20.9 ms (stutters) |
| ForagerFix, 60 | 60.0 | 60.0 | 16.5–16.9 ms (even) |
| ForagerFix, 30 | 30.0 | 60.0 | 33.2–33.5 ms (even) |

## Why borderless
A borderless window looks like fullscreen, but it is a normal window stretched over the whole monitor: the monitor does not change resolution or blink, **Alt+Tab** is instant and the game does not minimize, and the picture is scaled just like in fullscreen.

## Settings file
`ForagerFix.ini` in the game folder. Open it with Notepad, change a value and save. **Changes work at once, even while the game is running** (after about a second). The in-game options and Ctrl+F9 write to the same file.

| Setting | What it does |
|---|---|
| `[FPS] MaxFPS=60` | **60 (recommended)** or 30. Other values act as 60. |
| `[FPS] DisableVsync=1` | Turns off the game's vsync (it stutters on monitors that are not 60 Hz); the mod's limiter keeps the pace instead. |
| `[FPS] LogFrameTimes=0` | 1 = record smoothness measurements (`ForagerFix_frametimes.csv` and a summary every 5 s in `ForagerFix.log`). |
| `[FPS] Hotkey=1` | 1 = Ctrl+F9 enabled. |
| `[Display] Mode=borderless` | What the game's *fullscreen* means: `borderless` (recommended), `fullscreen` (the game's original fullscreen), `windowed` (always a normal window). |
| `[Display] Monitor=0` | Monitor for the game. 0 = where the game window is. 1, 2… = monitor with that number (the list is in `ForagerFix.log` after the game starts). |
| `[Display] Hotkey=F11` | Key for borderless ↔ window (F1–F24, `0` = off). |
| `[Display] Debug=0` | 1 = detailed log of window changes in `ForagerFix.log` (useful for bug reports). |
| `[General] Enabled=0` | Turns the mod off without uninstalling it. |

## Limitations
- **Windows only**, Steam version of Forager (tested with 4.1.9).
- **No more than 60 FPS:** the game cannot draw more frames without speeding up the whole game.
- **30 FPS does not reduce the load** on your PC (see above).
- **fps limit replaces the vsync row** in Options: the options panel has a fixed number of rows. With `[FPS] DisableVsync=0` the original vsync row comes back, and the FPS limit can then be changed only with Ctrl+F9 or in the ini.
- **Switching to or from the original fullscreen takes effect on the next game start:**
  - *yes* picked while the game runs borderless or windowed is saved and becomes true (exclusive) fullscreen on the next start; until then the game stays borderless, because the Steam overlay does not allow switching to exclusive mode live;
  - if the game was started in the original fullscreen, a change to *borderless* is saved and takes effect on the next start.
- **The first ~3 seconds** after the game starts (the logo) are not limited: the mod waits for the Steam overlay before it hooks in.
- **Only one `winmm.dll` mod** can be active in the game folder. The installer backs up an existing one and the uninstaller puts it back.

## Troubleshooting
- Something wrong? Set `[Display] Debug=1` and `[FPS] LogFrameTimes=1`, play for a minute and look at `ForagerFix.log` in the game folder (attach it to a bug report).
- To turn the mod off quickly: `[General] Enabled=0`.

## For developers

### Build
- Compiler: [llvm-mingw](https://github.com/mstorsjo/llvm-mingw) (32-bit target `i686-w64-mingw32`). Set the environment variable `LLVM_MINGW` to its folder, or put its `bin` folder on `PATH`.
- `build.cmd` → `build\winmm.dll` (x86, static, only system DLLs). `Install.bat` in a source checkout rebuilds it automatically when the sources are newer.
- A release package = `Install.bat`, `Uninstall.bat`, `install\`, `ForagerFix.ini`, `README.md`, `LICENSE` and the built `winmm.dll` in the top folder.

### Tests
- `test\run_harness.ps1`: limiter test without the game. A small program pretends to be `Forager.exe` (D3D11, Present with vsync); frame times are measured without and with the mod at 60 and 30.
- `test\run_display_harness.ps1`: borderless test without the game (fullscreen on/off through DXGI and the window style, Alt+Tab, resolution change, F11; modes `borderless` and `windowed`). Exit code 0 = OK.
- `test\check_glyphs.ps1`: every translation exists and uses only characters present in the game's language files (needs the game installed).

### How it works
- **Injection:** `winmm.dll` in the game folder as a *proxy*. `Forager.exe` (32-bit) imports `WINMM.dll`, and Windows looks in the game folder first. All 193 exports of the system winmm (with ordinals) are forwarded to `C:\Windows\SysWOW64\winmm.dll` (stubs generated by `tools/gen_winmm.mjs`). `version.dll` is left free for other mods.
- **No game files are changed.** Translations and other mods often patch `Forager.exe`/`data.win` and check their hashes, so everything is done at runtime from the DLL.
- **Core** (`src/core/`): `DllMain` loads the real winmm and, only in `Forager.exe`, starts a worker thread. The worker calls `Menu_Init()`, `Display_Init()` and `Fps_Init()`, hooks `IDXGISwapChain::Present`/`Present1` (vtable patch via a helper swapchain) about 3 s after the game window appears (`[General] HookDelayMs`; an earlier hook looped with the Steam overlay's own Present hook), then runs ticks every 50 ms and reloads `ForagerFix.ini` on change.
- **Module API** (`src/core/core.h`): `ff::IniInt/IniStr/IniWriteInt`, `ff::Log`, `ff::GameWindow()`, `ff::AddPrePresent/AddPostPresent`, `ff::AddPresentFilter` (skip showing a frame), `ff::AddConfigChanged`, `ff::AddTick`, `ff::AppendFile`, `ff::AddMenuOption`, `ff::Tr` / `ff::GameLanguage` / `ff::SetGameLanguage`. Files are written through Win32, not CRT stdio (which can be closed while the game exits).

| Module | Files | ini section |
|---|---|---|
| Core, translations | `src/core/*` | `[General]` |
| FPS limiter | `src/fps/*` | `[FPS]` |
| Window / borderless | `src/display/*` | `[Display]` |
| Options menu | `src/menu/*` | — |

- **Options menu:** a module registers an option with `ff::AddMenuOption({id, labelId, count, valueText, get, set})`. The menu module hooks the game's `objConfigMenu` events (found through the YYC function table), draws the rows and calls `set()`; values are always read through `get()`, so the menu, the hotkey and the ini cannot disagree. FPS registers `{"fps", "fpsLimit", 2}` (0 = 60, 1 = 30) and uses the vsync row. The game's *fullscreen* value stays 0/1 in its own `config.txt`; the third state lives in `[Display] Mode` (*no* = 0, *yes* = 1 + `fullscreen`, *borderless* = 1 + `borderless`).
- **Translations** (`src/core/lang.cpp`): the mod's strings (`borderless`, `fpsLimit`) for english, polski, german, french, spanish, portuguese, russian, turkish, chinese, chinese_traditional, japanese, korean, thai. *Yes/No* come from the game. The game's fonts contain only the glyphs the game uses, so every character must already appear in that language's `local\*.json`; `*` is a line break.
- **FPS:** in the Present hook, `SyncInterval=0` (with `DisableVsync=1`) and a wait for the next deadline at 60/s (fixed clock, high-resolution waitable timer + `QueryPerformanceCounter`, `timeBeginPeriod(1)`); after a long delay the clock restarts instead of catching up. With 30 a Present filter skips every second frame (the game gets `S_OK`). The game's counter draws the GML built-in `fps` (steps per second, always 60), so the mod finds that variable's getter (`push <getter>; push "fps"` in the runtime's registration code, signature-checked) and puts a jump to its own getter in process memory: in mode 30 it returns the frames shown in the last second, otherwise the original value. In Forager only the counter reads `fps`, so game speed is not affected. Ctrl+F9 uses a low-level keyboard hook and acts only while the game window is in front.
- **Display (borderless):** IAT patches in `Forager.exe` (`SetWindowLongW`, `SetWindowPos`, `MoveWindow`, `ShowWindow`, `ChangeDisplaySettingsW`, `CreateWindowExW`), swapchain vtable patches (`SetFullscreenState` always gets `FALSE` while the game still sees its own state through `GetFullscreenState`, `ResizeTarget`), DXGI Alt+Enter off, and a window subclass that keeps the `WS_POPUP` style and the monitor rectangle. `ChangeDisplaySettingsW` is blocked, so the monitor resolution never changes.

## License
[MIT](LICENSE). Forager is a game by HopFrog; this project is not affiliated with them and contains no game files.
