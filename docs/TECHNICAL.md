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

## What this version changes (0.9904)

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
make check    # export, import and resource checks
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
