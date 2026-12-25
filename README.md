# Library

OP-1 original · Hundekraft 3.4 beta 25 · NFP 4.9.0 · 0.1.0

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

Host previews show example files with OG UI Rounded V5 on a 320 × 160 grid. USB disk exchange and recording need testing on the device.

## Install

[library.knl](dist/library.knl)

Requires the NFP disk hooks. For the complete workflow, install Library and Clip Editor in one batch. The pair replaces the old TapeEdit shortcuts. Keep the original TapeEdit file and disable the old module if it is active. Library can browse without the editor.

These are experimental builds for the original OP-1. Keep a copy of your previous plugin before replacing it. In [Qennel](https://github.com/nicolasfpauly/Qennel), apply the selected file or files, restart and check that each one is loaded. Compatibility with unmodified Hundekraft is unverified.

## Build

Use the matching SDK and Blackfin toolchain. The source in `src/` is an overlay. The script works on a temporary copy and writes the binaries to `dist/`.

```sh
export KENNEL=/path/to/ext/kennel
export TC=/path/to/blackfin-toolchain
export PYTHON=python3.14
./build.sh
shasum -a 256 -c SHA256SUMS
```

## Credits

Nicolas Franck Pauly · NFP. Based on Hundekraft and pcppcp’s op1r work. Independent project for the Teenage Engineering OP-1. See [LICENSE](LICENSE) and [NOTICE](NOTICE).
