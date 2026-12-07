# Technical notes

For people who want to know what was wrong with muchfx, what this version
changes, or how to build it. For installing and using it, see the
[README](../README.md).

## What was wrong

The last original release, muchfx 0.9902 (2003), and the older MuchFX² (2001)
crash on current systems:

| Player | Symptom with 0.9902 | Cause |
|---|---|---|
| Winamp 5.666 | Crashes as soon as the *Add* window opens | It loaded every `dsp_*.dll` in the Plugins folder just to list it, and called each one the Winamp 2 way, without the window handle that plug-ins written for Winamp 5.5+ expect. Winamp's own `dsp_sps.dll` crashed on that (null read at `dsp_sps.dll+0x36a6`). |
| WACUP | Crashes a few seconds after adding a DSP | While listing plug-ins it loaded and unloaded *itself*, dropping the last reference to its own code while its window was still open (execute fault in an unloaded module). |
| Both | Memory damage with tempo plug-ins | The chain ran in the host's buffer, which only has room to grow once. A plug-in that returns more audio than it was given could write past the end; the heap damage showed up later, on exit. |

## What 0.9905 adds: skins

- Three built-in skins, chosen with a right-click on the stacker window
  (**Skin > Classic / Fusion / Modern**): *classic* is the 1999 artwork shown
  until now, *fusion* is the second 1999 skin that shipped with the source but
  was never selectable, and *modern* is new, drawn by `tools/make_modern_skin.py`
  in the style of Winamp Modern. The choice is applied at once and saved as
  `skin=` in the `[MuchFX]` section of `plugin.ini` (default `classic`).
- A fourth choice, **Custom**, appears when a file `dsp_muchfx_skin.bmp` exists;
  see [External skin](#external-skin-custom).
- List colours (background, selection bar, text, selected text, unticked
  entries, `[crashed]` / `[not loaded]` entries) are per skin. *Classic* and
  *fusion* keep exactly the colours their bitmaps carried.
- The list is now painted in a back buffer instead of into the skin bitmap
  itself, so a skin bitmap is never modified and can be swapped at any time.
- Nothing in the audio path changed.

The per-function list is in [changes-0.9905.txt](changes-0.9905.txt).

## Skin bitmap

All skins use one layout: a Windows BMP of **283 x 174** pixels (the built-in
ones are 8 bits per pixel). The window is 275 x 116 and rectangular (no window
region). Coordinates are x, y, width x height; "window" means the position in
the stacker window.

| Sprite | In the bitmap | Drawn at (window) |
|---|---|---|
| Title bar, focused | 0,0 275x12 | 0,0 |
| Title bar, not focused | 0,116 275x12 | 0,0 |
| Body (frame, list display, buttons in normal state, scroll arrows) | 0,12 275x104 | 0,12 |
| Window-shade strip, focused (the whole window in shade mode) | 0,128 275x14 | 0,0 |
| Window-shade strip, not focused | 0,142 275x14 | 0,0 |
| Scroll-bar track | 275,18 8x61 | 260,18 |
| Scroll thumb, normal / while dragged | 227,156 / 235,156 8x18 | 260, 20..60 |
| Check box off / on | 243,156 / 255,156 11x11 | 16, 23 + 13 x row |
| Colour swatches (read by 0.9904, documentation only now) | text 266,156 4x18; selection 270,156 4x18 | - |

Buttons: the normal image is the body itself (same position), the pressed image
is in the strip at y = 156.

| Button (action) | Window position and size | Pressed image |
|---|---|---|
| + (Add) | 11,86 23x18 | 19,156 |
| - (Remove) | 34,86 23x18 | 42,156 |
| CFG | 57,86 23x18 | 65,156 |
| move down | 80,86 23x18 | 88,156 |
| move up | 103,86 23x18 | 111,156 |
| ABOUT | 143,86 47x15 | 180,156 |
| LOAD | 208,86 23x18 | 134,156 |
| SAVE | 231,86 23x18 | 157,156 |
| window shade | 264,3 9x9 (normal image 264,3; in shade mode 264,131) | 1,156 (shade mode: 10,156) |

Hit areas that have no sprite of their own: list rows 11..255 x 22 + 13 x row
(13 px high, 4 rows), check box 16..27 inside a row, scroll bar 260..268 x
20..77, scroll up 258..270 x 79..85, scroll down 258..270 x 85..91, title (drag,
double-click = shade) 0..275 x 0..14.

How the list is painted: the body is copied to a back buffer; for each of the
four rows the selection bar is filled (and, for skins with *fill list*, every
other row in the list background colour; *modern* lets its own display show
through instead); the check box is copied from the strip; the text is drawn
with Arial 13 px, transparent background, clipped at x = 255, at x = 32,
y = 22 + 13 x row; then the track and the thumb are copied and the buffer goes
to the screen. Text colours come from the skin table (`skinTab[]` in
`src/muchfx.c`), no longer from the bitmap.

### Making a new skin

1. Copy `skins/muchfx_main_skin.bmp` as a template, or start from
   `tools/make_modern_skin.py` (which draws every sprite at the positions
   above). Keep the size and positions exactly.
2. The background behind a pressed button image and behind the thumb must
   match what is behind it in the window, because sprites are copied as
   rectangles (no transparency).
3. To build it in: add a `BITMAP` line to `muchfx.rc`, an id to
   `include/resource.h`, an entry to `skinTab[]` (and raise `SKIN_BUILTIN`,
   `SKIN_CUSTOM`, `SKIN_COUNT` and `IDM_SKIN_LAST`). Without rebuilding, use it
   as the custom skin (next section).
4. `python3 tools/preview_skin.py classic|fusion|modern|FILE.bmp out.png 3`
   shows the window as the code composes it (state `pressed` or `shade` as a
   fourth argument).

`make skin` re-runs `tools/make_modern_skin.py`; with the same Pillow version
(tested: 9.0.1) it reproduces `skins/muchfx_modern_skin.bmp` byte for byte.

### External skin (Custom)

- File `dsp_muchfx_skin.bmp`, looked for in the settings folder (the folder of
  the plug-in's `plugin.ini`, normally `%APPDATA%\Winamp\Plugins`) first,
  then in the folder of `dsp_muchfx.dll`. The first one found is used.
- Must be an uncompressed Windows BMP of exactly 283 x 174 (bottom-up or
  top-down) with 8, 24 or 32 bits per pixel; otherwise it is ignored, a line
  is written to the debug log, and the current built-in skin stays (at start-up:
  classic).
- Loaded with `LoadImage(..., LR_LOADFROMFILE)`. Choosing *Custom* again in the
  menu reloads the file.
- Optional `dsp_muchfx_skin.ini` in the same folder:

  ```
  [skin]
  fill_list=1            ; 1: paint the list rows in list_bg, 0: show the bitmap
  list_bg=0,0,0
  selected_bg=49,49,74
  text=0,255,0
  selected_text=0,255,0
  unticked_text=0,255,0
  crashed_text=0,255,0
  ```

  Missing keys keep the values shown (the classic colours).
- `tools/make_skin_from_winamp_modern.py --skin "<Winamp Modern folder>" OUT_DIR`
  writes both files from the Winamp Modern skin installed on your own machine,
  cutting the pieces named in that skin's XML element maps. The result contains
  that skin's artwork (credit: Sven Kistner, "Winamp5 Base Skin"; its `skin.xml`
  invites use "as a reference point to build your new Winamp5 skins").
- `skins/winamp-modern-match/` holds a ready-made external skin of this kind:
  the output of the script above with a new inside (panel tone curve, the
  player's song display behind the list, buttons built like the player's
  transport buttons), made by `tools/make_winamp_modern_match_skin.py --skin
  "<Winamp Modern folder>" --base <output of the script above> OUT_DIR`.
  It is not compiled into the DLL. The repository ignores `skins/local/`,
  `*.local.bmp` and any other `dsp_muchfx_skin.*` so experiments stay out.

## What 0.9904 changed

- The *Add* list is built from file names; a plug-in is loaded only when it is
  picked. The stacker never loads itself or another stacker (`dsp_mfx2.dll`,
  `dsp_muchfx*.dll`, `dsp_multiple.dll`, `dsp_stacker.dll`).
- `winampDSPGetHeader2` is called with Winamp's window handle, and the stacker's
  own export takes it. Any header version from 0x20 up is accepted.
- Hosted modules get Winamp's main window as `hwndParent`, not the stacker's.
- Every call into a hosted plug-in (load, header, getModule, Init, Config,
  ModifySamples, Quit) runs inside an exception frame. GCC has no `__try`, so the
  frame is written by hand in `src/guard.c`. A plug-in that faults is switched
  off, shown as `[crashed]`, and never called or unloaded again.
- `ModifySamples` runs the chain in a private buffer sized for worst-case growth.
  The host gets back at most twice what it supplied; surplus is carried over to
  the next block (capped at about two seconds) and cleared on a format change.
- The x87 control word, MXCSR and MMX state are restored after each plug-in call.
- The chain is protected by a lock shared by the audio thread and the UI thread.
- The UI thread holds its own reference on the DLL and releases it last.
- Settings and the description cache go to `<player settings>\Plugins`, found
  with `IPC_GETINIDIRECTORY`; old files in the Plugins folder are still read.
- All fixed-size string buffers are bounded.
- `DllMain` replaces a `_DllMainCRTStartup` stub that kept the C runtime from
  starting.

The complete per-function list is in
[changes-0.9903-0.9904.txt](changes-0.9903-0.9904.txt). The original
documentation is in [dsp_muchfx.txt](dsp_muchfx.txt).

## Known limits

- **Skins:** the window keeps its fixed 275 x 116 size and rectangular shape in
  every skin; the list font (Arial 13 px) is the same in every skin.

- **Decoders that refuse extra audio.** When a DSP returns more samples than it
  received (slowing down), some input plug-ins produce static: in Winamp 5.666
  FLAC, MP4/AAC and module formats, in WACUP 1.99.59 FLAC. It happens without the
  stacker too. PaceMaker's documentation describes the same thing for AAC.
- **No flush on seek.** Winamp gives DSP plug-ins no flush call, so after a seek
  with a heavy slow-down up to about two seconds of carried-over audio may play.
- **Threads started by a hosted plug-in** are outside the exception frame.
- The exception frame follows the documented x86 SEH layout but has only been
  exercised by the tests listed in the README.

## Debug log

With an empty `dsp_muchfx.debug` beside the DLL, the plug-in appends to
`dsp_muchfx.log` (player settings folder, else `%TEMP%`): one line per step
(start-up, each plug-in loaded with path, header version, module pointers, Init
result, add/remove, shutdown), and at most once a second the samples in and out
of the host and of each module, plus any processor-state change it had to undo.
The file is flushed after every line, so the last line shows where a crash
happened.

## Build

Cross-built on Linux with MinGW-w64 (32-bit):

```
sudo apt install gcc-mingw-w64-i686
make          # build/dsp_muchfx.dll
make check    # export, import and resource checks (lists bitmaps 138, 139, 140)
make skin     # optional: redraw skins/muchfx_modern_skin.bmp (needs Python 3 + Pillow)
```

- ANSI build, `-O2 -Wall -Wextra`, no warnings.
- Static libgcc. Imports: COMDLG32, GDI32, KERNEL32, USER32, msvcrt only.
- Exports: `winampDSPGetHeader2` only (undecorated, via `dsp_muchfx.def`).
- DEP and ASLR compatible.

Two builds of the same source differ in a few bytes (the build time stored in the
file), so a rebuilt DLL does not have the same checksum as the released one.

The Visual C++ 6 project files (`muchfx.dsp`, `muchfx.dsw`) and the NSIS script
are kept from 0.9902 and were not updated.

## How it was tested

By hand, on one Windows 11 23H2 virtual machine, in Winamp 5.666 build 3516
(patched) and WACUP 1.99.59.25734 (x86). The crashes of 0.9902 were diagnosed
from the players' crash dumps. Nothing was run on the build machine, which
cannot run Windows programs.
