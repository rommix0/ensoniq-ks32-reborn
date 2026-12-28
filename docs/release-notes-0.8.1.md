# KS-32 0.8.1

## Fixed

- **Edit pages.** On a page with two or more parameters, Left and Right left the old parameter blinking along
  with the new one, and only the new one could be changed. Now only the selected parameter blinks.

## Changed

- **Display.** The background is darker and the characters are brighter, so the text is easier to read.
- **Memory file.** The settings page now says when `ks32-memory.bin` does not exist yet. You do not need to find or
  supply this file: without it the machine starts with a blank memory. The Standalone creates it. The plugin keeps
  its memory in your project.

## Downloads

- **Windows x64:** `KS-32-0.8.1.zip`
- **Linux x64:** `KS-32-0.8.1-linux.tar.gz`

Each holds the Standalone, the VST3 and the guide (`APP-GUIDE.md`). **The Ensoniq ROMs are not included**: you need
your own dumps of the six files listed in the README. On the first start, open the gear on the left of the panel
and choose the folder that holds them.
