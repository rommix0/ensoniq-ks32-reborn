# KS-32 0.9.0

## New

- **Hide the keys.** The keyboard button beside the gear hides the on-screen keys and wheels and shortens the window.
  Click it again to bring them back. The choice is saved, and the Standalone and the plugins share it. MIDI plays as
  before while the keys are hidden.
- **macOS download.** The Standalone, the VST3 and an Audio Unit, for Apple Silicon and Intel, macOS 11 or later.
  Until now the macOS version had to be built from source.

## Fixed

- **Left and Right.** The two buttons were swapped on the edit pages. Right now moves to the next parameter and Left
  to the one before.
- **Settings.** With several KS-32s open, changing a setting in one could undo a change made in another. Each change
  now saves only its own setting.

## Downloads

- **Windows x64:** `KS-32-0.9.0.zip`
- **Linux x64:** `KS-32-0.9.0-linux.tar.gz`
- **macOS (Apple Silicon and Intel):** `KS-32-0.9.0-macos.zip`

Each holds the Standalone, the VST3 and the guide (`APP-GUIDE.md`); the macOS one has the Audio Unit
(`KS-32.component`) too. **The Ensoniq ROMs are not included**: you need your own dumps of the six files listed in the
README. On the first start, open the gear on the left of the panel and choose the folder that holds them.

**On macOS**, the download is not notarized by Apple, so macOS blocks it. Unpack it, then run this in Terminal before
you start the app or copy the plugins:

```bash
xattr -dr com.apple.quarantine ~/Downloads/KS-32-0.9.0-macos
```
