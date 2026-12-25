# Library

OP-1 original · Hundekraft 3.4 beta 25 · standard · 0.3.0 · experimental

Browse clips, recordings and samples without leaving Tape. Press **Shift + Tape** with the transport stopped. Turn blue to choose a source, then turn green to browse and audition the files.

<br>

<img src="images/preview.png" alt="Library showing six clips with durations and Bass LP selected" width="640">

<br>

## Loops

1. Stop Tape and set IN and OUT. Hold **Shift + Lift** for 800 ms until the save starts. Wait for **loop saved**. A shorter tap invokes the original Shift + Lift operation on release, which can cut audio from Tape.
2. Open **Shift + Tape**, turn blue one step to **Loops** and turn green to browse. **Play** restarts the preview and **Stop** silences it. The four lanes repeat together.
3. Toggle **T1–T4** to include or mute each lane. Filled numbers show the lanes you will lift. Press **Lift** to arm the selection and return to Tape.
4. Locate an empty destination and press **Drop** with Tape stopped. The selected lanes return to their original track numbers. **Stop** on Tape cancels a pending selection. A successful Drop consumes it.

Loops uses its own file-backed selection because the stock clipboard accepts a single track or all four. The normal clipboard is separate. A subsequent native Drop can paste its previous contents. Use **Shift + red press** to rename a loop or hold red for two seconds to delete it.

The internal folder `/yaffs2/user/loops` holds up to 64 numbered `.loop` files, subject to free space. Each stores four 44.1 kHz mono 16-bit lanes, silence, relative clip boundaries, BPM and a CRC. Files use about 353 kB per second plus a header. The preview plays at the original speed. Drop leaves the destination tempo and loop points unchanged. No time stretching or USB folders.

A capture is refused if a boundary would create a clip shorter than the firmware minimum. Drop checks the checksum, clip capacity, end of tape and destination audio before writing. A selected lane with no clips is skipped. Existing clips and nonzero audio block a paste on the target lanes. Recovery after an I/O error is best effort. Keep a backup and test on a spare tape before using this on a project.

## From a sound to an edit

Press green to enter a folder. Press the scissors to open the selected file in [Clip Editor](https://github.com/nicolasfpauly/clipeditor). Press the scissors again to return to your selection.

Press the blue encoder to cycle between names, durations and file sizes.

<br>

<img src="images/size.png" alt="The same clip list showing file sizes" width="640">

<br>

## Record directly

Select **Recording → + New**. Choose the source with Shift + Mic. Use Mic to switch the input on or off, then press REC and STOP. With Clip Editor installed, the new take opens for editing.

To copy an existing clip from Tape, stop the head over the clip and hold Tape.

The screenshots above show the earlier 0.2.0 layout with example files with OG UI Rounded V5 on a 320 × 160 grid.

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
sh tests/run.sh
```

## Credits

Nicolas Franck Pauly · NFP. Based on Hundekraft and pcppcp’s op1r work. Independent project for the Teenage Engineering OP-1. See [LICENSE](LICENSE) and [NOTICE](NOTICE).
