# Library

OP-1 original · Hundekraft 3.4 beta 25 · standard · 0.2.0

Browse clips, recordings and samples without leaving Tape. Press **Shift + Tape** with the transport stopped. Turn blue to choose a source, then turn green to browse and audition the files.

<br>

<img src="images/preview.png" alt="Library showing six clips with durations and Bass LP selected" width="640">

<br>

## From a sound to an edit

Press green to enter a folder. Press the scissors to open the selected file in [Clip Editor](https://github.com/nicolasfpauly/clipeditor). Press the scissors again to return to your selection.

Press the blue encoder to cycle between names, durations and file sizes.

<br>

<img src="images/size.png" alt="The same clip list showing file sizes" width="640">

<br>

## Record directly

Select **Recording → + New**. Choose the source with Shift + Mic. Use Mic to switch the input on or off, then press REC and STOP. With Clip Editor installed, the new take opens for editing.

To copy an existing clip from Tape, stop the head over the clip and hold Tape.

Host previews show example files with OG UI Rounded V5 on a 320 × 160 grid.

## Install

[library.knl](dist/library.knl)

Install only library.knl with Qennel and restart. Keep a backup. Disable legacy TapeEdit if it owns Shift + Tape. Keep your normal FX Presets setup. Library needs neither FX Presets nor NFP. Scissors requires a compatible Clip Editor using clipeditor.ui v1. Existing private clips, settings and recordings use the same paths. This version does not add USB DISK folders.

The standalone build passed host simulations with mocked device services and a beta 25 import and relocation check. Hardware verification is outstanding.

## Build

Use the matching SDK and Blackfin toolchain. The source in `src/` is an overlay. The script works on a temporary copy and writes library.knl to `dist/`.

```sh
export KENNEL=/path/to/ext/kennel
export TC=/path/to/blackfin-toolchain
export PYTHON=python3.14
./build.sh
shasum -a 256 -c SHA256SUMS
```

## Credits

Nicolas Franck Pauly · NFP. Based on Hundekraft and pcppcp’s op1r work. Independent project for the Teenage Engineering OP-1. See [LICENSE](LICENSE) and [NOTICE](NOTICE).
