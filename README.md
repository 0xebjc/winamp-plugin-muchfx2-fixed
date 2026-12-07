# MuchFX² for Winamp, fixed

Run **several sound effects at once** in Winamp or WACUP.

Winamp can only use one DSP/effect plug-in at a time. MuchFX is a "stacker": you
select it as your one plug-in, and it runs a whole chain of others inside itself.
The original stopped working on modern Windows; this is an **unofficial fix**.

Tested on Windows 11 with:

- **WACUP** 1.99.59 (x86)
- **Winamp 5.666** (the patched "redux" release)

## Install

1. Download `dsp_muchfx_0.9905.7z` from the [Releases](../../releases) page.
2. Close Winamp / WACUP.
3. Extract the archive into the player's own folder, usually
   `C:\Program Files (x86)\Winamp` or `C:\Program Files (x86)\WACUP`.
   Everything in it is inside a `Plugins` folder, so the files land in the
   player's `Plugins` folder. Say yes if Windows asks for administrator
   permission or whether to replace files.
4. If there is an older `dsp_mfx2.dll` in the `Plugins` folder, delete it.

Windows 11 opens `.7z` files itself; on older Windows use [7-Zip](https://www.7-zip.org).

The archive holds `dsp_muchfx.dll`, the extra *Winamp Modern match* skin
(two `dsp_muchfx_skin` files), the notes (`dsp_muchfx.txt`) and the licence.

## Use

1. Start the player and open **Preferences** (Ctrl+P).
2. Go to **Plug-ins**, then **DSP/Effect**.
3. Select **muchfx 0.9905 (2026 fix)**. A small MuchFX² window appears.
4. In that window press **+** to add an effect. Pick one from the list and press OK.
5. Repeat for each effect you want. They run from top to bottom.

In the MuchFX² window you can also:

- tick or untick an effect to switch it on or off
- move an effect up or down the chain with the arrow buttons
- open an effect's own settings with **CFG**
- remove an effect with **-**
- save and load a chain with **SAVE** and **LOAD**

## Skins

Right-click the MuchFX² window and pick **Skin > Classic**, **Fusion** or
**Modern**. The change shows at once and is remembered. Classic is the default.

| Modern | Classic |
|---|---|
| ![Modern skin](docs/skin-modern.png) | ![Classic skin](docs/skin-classic.png) |

### Winamp Modern match (extra skin)

![Winamp Modern match skin](docs/skin-winamp-modern-match.png)

A closer match to the player's own Winamp Modern skin, built from that skin's
artwork. It comes with the download (the two `dsp_muchfx_skin` files beside
`dsp_muchfx.dll`): right-click the MuchFX² window and pick **Skin > Custom**.

Any skin bitmap named `dsp_muchfx_skin.bmp` works the same way, so you can make
your own. Format: [docs/TECHNICAL.md](docs/TECHNICAL.md#external-skin-custom).

## Good to know

- **A change takes a second or two to be heard.** The player has already prepared
  that much sound. This is normal.
- **Slowing music down can cause static with some file types.** This affects
  tempo and pitch effects such as PaceMaker, with or without MuchFX: in Winamp
  5.666 with FLAC, M4A and tracker files, in WACUP with FLAC. Speeding up is fine.
- **Use current versions of your effects where they exist.** Very old plug-ins can
  still misbehave on their own. PaceMaker 1.1 does, for example; 2.7.3 is fine.
- **If one effect crashes, MuchFX switches it off** and marks it `[crashed]`,
  and the music carries on.
- It is a 32-bit plug-in: for Winamp 5.x and for the 32-bit (x86) build of WACUP,
  not the 64-bit WACUP.

## Effects it was tried with

Center Cut, DFX, Enhancer 0.17, Nullsoft Signal Processing Studio and
PaceMaker 2.7.3, all running together, added and removed while music played,
with no crash in either player. Others should work but were not tried.

## Something went wrong?

Create an empty file called `dsp_muchfx.debug` next to `dsp_muchfx.dll` and run
the player again. MuchFX then writes what it is doing to `dsp_muchfx.log` in the
player's settings folder (type `%APPDATA%\Winamp` into Explorer's address bar),
or in `%TEMP%`. Open an issue here and attach that file.

## More detail

What was broken, what was changed and how to build it from source:
[docs/TECHNICAL.md](docs/TECHNICAL.md).

## Credits and licence

- **Marc S. Ressl** wrote the original MuchFX / MuchFX².
- **Nehal Mistry** continued it as the open-source *muchfx* (2003):
  https://sourceforge.net/projects/muchfx/
- **0xEBJC**: the 2026 fixes here.
- **Sven Kistner** made the *Winamp Modern* skin ("Winamp5 Base Skin") that
  ships with Winamp. The extra skin in `skins/winamp-modern-match` is built from
  its artwork, following the note in that skin's `skin.xml`: "Please feel free
  to use this skin as a reference point to build your new Winamp5 skins."

This is not the original authors' work and is not endorsed by them.
BSD licence, the same as muchfx 0.9902: see [LICENSE](LICENSE). The licence
covers the code and the three built-in skins; the artwork in
`skins/winamp-modern-match` remains its authors'.
