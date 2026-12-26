# KS-32 0.8.0

The panel now looks more like the instrument, and the KS-32 sends MIDI.

## New

- **Display.** Yellow-green 5 x 7 dot characters on an olive window in a black bezel, as on a real KS-32. It
  was amber text in a system font.
- **LEDs and bank buttons.** The LEDs are yellow-green. Banks 0 to 3 are labelled Internal, ROM, Card A and
  Card B, as printed on a real unit. The buttons do what they did before.
- **MIDI out.** Panel keys, sound picks, Play and Stop, sequences and sysex go to the Standalone's MIDI output
  (choose it on the gear page) or to the plugin host. Notes arriving on MIDI in are not sent out again.
- **App icon.**
- **macOS.** The Standalone, the VST3 and a new Audio Unit build from source on a Mac. There is no macOS
  download.

## Fixed

- Incoming sysex messages longer than 1024 bytes are no longer cut short. The limit is now 65,535 bytes.
- The small DC offset left on the outputs after a note is gone.

## Good to know

- To use an editor or librarian, set **System Excl= ON** (System/MIDI, Screen 8, then Up/Yes). A new memory has
  it OFF. Dumps run at real MIDI speed: all the internal programs take about 10 seconds each way.
- Not done: the memory card (the slot reads empty), the Record button, and a few display characters, which are
  drawn blank.

## Downloads

- **Windows x64:** `KS-32-0.8.0.zip`
- **Linux x64:** `KS-32-0.8.0-linux.tar.gz`

Each holds the Standalone, the VST3 and the guide (`APP-GUIDE.md`). **The Ensoniq ROMs are not included**: you need
your own dumps of the six files listed in the README. On the first start, open the gear on the left of the panel
and choose the folder that holds them.

Thanks to Mike Jennings (tymcode) for MIDI out, the sysex and DC fixes, the icon and the macOS build.
