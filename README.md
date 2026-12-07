# winamp-plugin-muchfx2-fixed

**Unofficial fix** of the *muchfx* DSP stacker for Winamp, so that it runs on
current Windows again. A DSP stacker lets Winamp (which loads only one DSP/effect
plug-in at a time) run several of them in a chain.

Tested on Windows 11 (23H2) with both:

- **WACUP** 1.99.59 (x86)
- **Winamp 5.666** build 3516, the patched "redux" release

This is not the original authors' work and is not endorsed by them. See
[Credits](#credits).

## What was wrong

The last original release, muchfx 0.9902 (2003), and the older MuchFX² (2001)
crash on current systems:

| Player | Symptom with 0.9902 | Cause |
|---|---|---|
| Winamp 5.666 | Crashes as soon as the *Add* window opens | It loaded every `dsp_*.dll` in the Plugins folder just to list it, and called each one the Winamp 2 way, without the window handle that plug-ins written for Winamp 5.5+ expect. Winamp's own `dsp_sps.dll` crashed on that. |
| WACUP | Crashes a few seconds after adding a DSP | While listing plug-ins it loaded and unloaded *itself*, removing its own code from memory while its window was still open. |
| Both | Memory damage with tempo plug-ins | The chain ran in the host's buffer, which only has room to grow once. A plug-in that returns more audio than it was given (tempo/pitch) could write past the end. |

## What this version changes (0.9904)

- The *Add* list is built from file names; a plug-in is loaded only when you pick it.
  The stacker never loads itself or another stacker.
- Hosted plug-ins are called with Winamp's real window handle, and get Winamp's
  main window as their parent.
- Every call into a hosted plug-in is guarded. A plug-in that faults is switched
  off and shown as `[crashed]` instead of taking the player down.
- The chain runs in the stacker's own buffer. The host gets back at most twice
  what it supplied; any surplus is carried over to the next block.
- Adding, removing and reordering plug-ins is locked against the audio thread.
- Processor floating-point/MMX state is restored after each plug-in.
- Settings are stored in the player's settings folder, not in `Program Files`.
- Fixed-size text buffers are bounded; shutdown order is made safe.

The full list is in [`docs/changes-0.9903-0.9904.txt`](docs/changes-0.9903-0.9904.txt).

## Install

1. Close the player.
2. Remove any older `dsp_mfx2.dll` or `dsp_muchfx.dll` from the player's `Plugins` folder.
3. Copy `dsp_muchfx.dll` (from the Releases page) into `Plugins`.
4. Start the player. In Preferences, *Plug-ins*, *DSP/Effect*, select
   **muchfx 0.9904 (2026 fix)**.
5. Use the stacker's small window to add plug-ins to the chain.

It is a 32-bit plug-in, for Winamp 5.x and for the 32-bit (x86) build of WACUP.

## What was tested

By hand, on one Windows 11 virtual machine:

- Center Cut, DFX, Enhancer 0.17, Nullsoft Signal Processing Studio and
  PaceMaker 2.7.3 running together, added and removed during playback.
- No crash on adding, removing or on closing the player, in either player.

That is the extent of it. Other plug-ins may behave differently.

## Known limits

- **Tempo/pitch plug-ins and some decoders.** Slowing music down makes a DSP
  return more audio than it received. Some input plug-ins do not accept that and
  produce static (in Winamp 5.666: FLAC, MP4/AAC and module formats; in WACUP
  1.99.59: FLAC). This happens with or without the stacker and is a limit of the
  decoder, as PaceMaker's own documentation notes for AAC.
- **A change is heard after 1 to 2 seconds.** That is the player's output buffer.
- After a seek with a heavy slow-down, up to about two seconds of earlier audio
  may still play, because Winamp gives DSP plug-ins no "flush" call.
- A fault inside a thread that a hosted plug-in starts by itself cannot be caught.
- Very old plug-ins can still be unstable. PaceMaker 1.1, for example, misbehaves
  on its own; 2.7.3 is fine.

## Debug log

Create an empty file named `dsp_muchfx.debug` beside the DLL. The plug-in then
appends one line per step, and once a second the amount of audio in and out of
each hosted plug-in, to `dsp_muchfx.log` in the player's settings folder
(`%APPDATA%\Winamp\`), or in `%TEMP%` if that cannot be found. Off by default.

## Build

Cross-built on Linux with MinGW-w64 (32-bit):

```
sudo apt install gcc-mingw-w64-i686
make          # build/dsp_muchfx.dll
make check    # export, import and resource checks
```

The DLL exports only `winampDSPGetHeader2` and imports only Windows system
libraries. Two builds of the same source differ in a few bytes (the build time
stored in the file), so a rebuilt DLL will not have the same checksum as the
released one.

The original Visual C++ 6 project files (`muchfx.dsp`, `muchfx.dsw`) and the
NSIS script are kept from 0.9902 and were not updated.

## Credits

- **Marc S. Ressl**: MuchFX / MuchFX², the original stacker (1998-1999 in the source; MuchFX² released 2001).
- **Nehal Mistry**: muchfx 0.99xx, the open-source continuation (2003),
  https://sourceforge.net/projects/muchfx/
- **0xEBJC**: the 2026 fixes in this repository.

## Licence

BSD licence, as for muchfx 0.9902. See [`LICENSE`](LICENSE). The original
copyright notice, conditions and disclaimer are kept, as the licence requires.
