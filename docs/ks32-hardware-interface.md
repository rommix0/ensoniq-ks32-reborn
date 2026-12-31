# KS-32 hardware interface (found by running the OS)

The facts the emulated KS-32 (`src/ks32/machine.{h,cpp}`) relies on. Each comes from running
the user's OS ROM (v3.01) and reading the bus trace, interrupt acknowledges, exception counts
and what the firmware transmits. The firmware is run, never studied (user ruling 2026-10-23).
Each section gives the fact, how it was found, the alternatives tried, the confidence and the
decision entry in `docs/decisions.md`.

**How the evidence was gathered (Plan 6 Task 3).**
- `ks32emu boot --ms 5000 --trace unmapped,iack,duart` was run on the Task 2 machine.
- A scratch harness, not committed, was a copy of the machine with run-time switches for each
  candidate. It printed exception counts, acknowledges, unmapped accesses, RAM accesses by
  region, DUART writes, ESP halt edges, the transmitted bytes and an FNV-1a hash of the device
  trace.
- "Gets further" means: new kinds of device access (device, register, read or write), fewer
  unmapped or fault events, and no unexpected-event message ("Unexpected Event ID = n", service
  manual PDF p11) in the bytes sent on DUART channel B (the panel link).

**Where the boot ends.** With the wiring below the boot reaches a steady state.
- The last new kind of device access comes at 1066 ms.
- The last byte of the start-up text comes at 1916 ms. The text is "ENSONIQ KS-32", then
  "WARNING! Battery low. See manual.", sent on channel B. The battery warning is Task 6's analog
  inputs.
- After that the CPU idles in STOP with the interrupt mask at 0. The 1 ms tick runs, and the
  stack pointer is the same at 2.9 s and at 10 s.
- The steady state is the low-battery warning on the panel display, which waits for a button
  ("Press any button to continue", service manual PDF p12). See "Front panel: display and LEDs".
- `kBootMs` was 2900, which is 1916 ms plus 50 %, rounded up.

**Task 6 update.** With the analog inputs at their K13 resting values (battery nominal) the boot
ends on the play screen instead (see "Analog inputs"). The last panel byte is written at 2121 ms
and nothing is sent in the 10 s after it. The last new kind of device access comes at 1997 ms.
`kBootMs` = 3200, which is 2121 ms plus 50 %, rounded up.

## Memory map (K1)

**Fact.**

| Addresses | What |
|---|---|
| 0xC00000–0xC3FFFF | ROM. Upper EPROM = even bytes. Lower EPROM = odd bytes, mirrored every 0x20000 |
| 0x000000–0x03FFFF and 0xFF0000–0xFFFFFF | 64 KB of RAM. A16 and A17 are not decoded, so 0x000000–0x03FFFF holds four mirrors and 0xFF0000 is a fifth. Reads of 0–7 come from ROM 0xC00000–7 until the first write into 0–7 |
| 0x200000–0x20001F | OTIS (words) |
| 0x260000–0x2601FF | ESP (odd bytes) |
| 0x280000–0x28001F | DUART (odd bytes) |

Nothing else is touched in the boot: 0 unmapped accesses.

**How it was found.**
- Under the Task 2 map (RAM only at 0–0xFFFF and 0xFF0000), the firmware writes long zeros over
  0x000000–0x03FFFF from about cycle 45 000 to 2 405 050. That is 98 304 unmapped addresses
  (0x010000–0x03FFFE), writes only.
- Later, with a working serial clock, it makes a RAM-size probe:
  - a word write to 0x008000;
  - a word write to 0x018000;
  - a read of 0x018000, then a read of 0x008000.

  These two addresses meet exactly when the RAM is 64 KB.
- The firmware adapts to the answer:
  - with 64 KB it keeps a work area at 0x008400–0x008BFF;
  - with 128 KB or 256 KB it keeps it at 0x038400–0x038BFF.

  Each is the linear alias of 0xFF8400–0xFF8BFF under that size, the area it uses most.
- After the probe, every access lands in the map above. The boot test
  `ks32_firmware_boot_is_fully_mapped` also finds no byte access to OTIS and no even-byte access
  to the ESP or the DUART.

**Alternatives.**

| Candidate | Result |
|---|---|
| Task 2 map (nothing at 0x010000–0x03FFFF) | Rejected. The boot fails with "Unexpected Event ID = 130" (divide by zero, vector 5), and unmapped accesses run up to 0x04891C |
| 128 KB or 256 KB of RAM | Also boots, with the same outcome. Its trace differs from 64 KB only in timing; 128 KB and 256 KB give the same trace hash. The boot cannot tell them apart. 64 KB follows the service manual ("64K of RAM", PDF p4). The RAM-chip note (PDF p13, U28/U33, "pin 28 (or 32)") suggests a variant with 128K x 8 parts |
| (a) A separate RAM at 0x000000 | Same trace hash as the shared RAM, so not distinguishable. One chip pair (U28/U33) serves both windows, so they are one RAM |
| (b) The vector overlay ends at the first access outside 0–7 | Rejected. No device access at all in 5 s |

**Confidence.** High for the windows and the overlay. Medium for the RAM size (64 KB).
**MAME.** Not compared.

## Interrupts (K2)

**Fact.**
- The DUART answers the interrupt acknowledge with its IVR. The firmware writes IVR = 0x40, so
  vector 64 is taken.
- The levels stay at DUART 3 and OTIS 1 (autovector), with Low confidence. Task 7 played notes to
  settle them, and the evidence cannot tell the levels apart (below).
- OS v3.01 never enables an OTIS voice interrupt, at boot or with notes playing, so the OTIS IRQ
  never asserts and its level is unobservable with this firmware.

**How it was found (Task 3, boot).**
- **Vectored versus autovector.** The boot clock test enables the C/T interrupt (IMR = 0x08)
  and waits in STOP.
  - With the IVR answer: one vector-64 interrupt; the firmware stops the counter and goes on.
  - With autovector: vector 24 + level is taken. With a serial clock, the firmware then reports
    "Unexpected Event ID = 138" (spurious interrupt, at level 1) or 139 (unused vector, at
    level 4).
- **IMR values written:** 0x08 (clock test), 0x00, 0x2B (TxRDYA, RxRDYA, C/T, RxRDYB), then 0x00
  again. IVR = 0x40 is written twice.
- **Level.**
  - DUART levels 1 to 6 give identical behaviour: the same exception counts, the same kinds of
    access and the same display text. Level 7 breaks the boot (vector 4).
  - A histogram of the interrupt mask (SR bits 10..8, sampled before every instruction, 10 s)
    shows the masks 0, 5 (6 instructions in all) and 7. Mask L also appears, but only inside
    the level-L handler.
  - The firmware idles at mask 0, so any level from 1 up is serviced. The short mask-5 section
    fits a device at level 5 or below.

**How it was found (Task 7, notes playing).** A scratch harness, not committed, booted a copy of
the machine with run-time levels and then played three loads over MIDI in:
- the 64-message burst of `ks32_firmware_midi_burst_no_overrun`, then 3 s, a note and its release;
- 24 notes held for 3 s, then 100 notes 20 ms apart, then program change 5;
- middle C on each of the 16 channels, held 300 ms and released.

It counted the acknowledges by level and vector, the exception counts, the OTIS control-register
writes (CR, register 0 of a voice page) with IRQE set and the reads of IRQV (register 14). It also
took the PCM hash, the display and the SR mask before every instruction.
- **OTIS.** No CR write sets IRQE (0 of 198 in the burst, 0 of 764 in the held-notes load), and
  IRQV is never read. No voice can raise the IRQ, so the OTIS level cannot matter. Only OTIS
  levels 1 and 5 were run, and the two match exactly (OTIS 5 / DUART 3 against OTIS 1 /
  DUART 3); levels 2 to 4 and 6 are inferred, because IRQE is never set.
- **DUART.** Levels 1 to 6 give the same PCM hash under each load (0x2f0aade924b2e5d5 for the
  burst, 0xf0a82d4402179384 for the held notes). They also give the same exception counts and
  the same displays. No spurious or autovectored interrupt is taken (vectors 24-31: 0), and no
  unexpected-event message appears. Every acknowledge is the DUART's vector 64. MIDI notes start
  and release the same way, with 0 receive overruns.
- **Masks.** With notes playing the masks are 0 and 7 outside the handlers. Inside the level-L
  handler they are L and L - 1, whatever L is (with the DUART on level 3: masks 3 and 2; on
  level 4: 4 and 3). A mask relative to the handler's own level bounds nothing. Mask 5 does not
  appear with notes playing.

**What the evidence decides.** The DUART is vectored (IVR), and its level is 1 to 5 (Task 3's
mask-5 section; level 7 breaks the boot). It decides nothing among 1 to 5, and nothing at all about
OTIS. The values are kept as they were (ruling T7-2). Their only basis is a recollection of MAME's
esq5505 driver (DUART on IRQ 3, OTIS on IRQ 1), which was recalled and not checked. A firmware
path that enables OTIS interrupts (the sequencer, perhaps) would be the place to look again.

**Alternatives.** Autovector was rejected (events 138 and 139). DUART levels 1 to 6 and OTIS
levels 1 and 5 were run, and are identical. The rest of OTIS 1 to 6 is inferred, because IRQE is
never set. The admissible DUART range is 1 to 5, by the masks (level 7 breaks the boot).

**Confidence.** High for the IVR answer. Low for both levels.
**MAME.** Not compared. The values equal the recalled MAME values, unchecked.

## Clocks (K3, K16)

**Fact.**
- The CPU and OTIS run at 15 238 090 Hz, and a voice slot is 16 CPU clocks. The DUART X1 is
  4 MHz. The ESP gets 89 instruction periods per frame.
- All four DUART serial clocks are external 16x clocks at 500 kHz (16 MHz / 32, findings B):
  - TxCA = IP3 and RxCA = IP4 (MIDI, K3);
  - TxCB = IP5 and RxCB = IP2 (panel link, K16).

  That is 31 250 baud, 128 X1 clocks per bit.

**How it was found.**
- **Boot clock test** (the DUART write summary):
  - IVR = 0x40, CTUR/CTLR = 0x09/0xC4 (preload 2500), ACR = 0x30 (counter, X1/16),
    IMR = 0x08;
  - a start (read of register 14), one vector-64 interrupt, a stop (read of register 15);
  - then ACR = 0x60.

  OTIS keeps ACT = 0x1F, so `activeVoices()` is 32: the clock ratio passes the firmware's own
  test (findings B).
- **System tick:** ACR = 0x60 (timer, X1), preload 0x07D0 (2000), so one interrupt per 1 ms.
- **Serial clocks.** The firmware writes CSRA = CSRB = 0xEE: all four clocks from IP pins, at
  16x (data sheet table 4-5, PDF p33; table 4-2, PDF p29).
  - Without a clock, channel B never sends. The firmware then waits for TxRDY/TxEMT in a masked
    loop at 550 ms, after THRB = 0x80.
  - Channel A carries MIDI: control changes in running status, then pitch bend. So its rate is
    the MIDI 31 250 baud.
  - For channel B, 16x clocks of 0.5, 1 and 2 MHz all boot with the same display text; only
    the timing moves.
  - So K16 (channel B at 500 kHz, the same source as MIDI) has no evidence yet. It is revisited
    in Tasks 4–5.
  - Task 4 found a lower bound only. There is no start-up handshake, so there is no reply timing
    to measure. But while it sends the warning, the firmware writes THRB on every 1 ms tick
    without waiting for TxRDYB: at 9600 baud the trace shows ISR = 0x08 (TxRDYB clear) at
    1903.074 ms and a THRB write at 1903.121 ms all the same, which overwrites the waiting
    character. A panel character is 11 bits (MR1B = 0x13: 8 data bits, no parity; MR2B = 0x0F:
    2 stop bits), so the link must run at 11 000 baud or more (a 16x clock of 176 kHz or more).
    At 153.6 kHz (9600 baud) the warning loses characters; at 250 kHz and above the stream is the
    same as at 500 kHz.

- **MIDI in (Task 7).** Notes, program changes and a 64-message burst sent to channel A at
  31 250 baud are received with no overrun (see "MIDI").

**Confidence.** Medium for the CPU and DUART clocks (they pass the clock test, which constrains
only their ratio). High for channel A, confirmed by MIDI in. Low for channel B.
**MAME.** Not compared.

## MIDI (K3)

**Fact.**
- MIDI in and out are DUART channel A (`kMidiChannel`), the channel that is not the panel link.
  The firmware writes CSRA = 0xEE: both directions from the external 16x clocks on IP4 (RxCA)
  and IP3 (TxCA) at 500 kHz. That is 31 250 baud, `rxBitClocks(0) == 128` after the boot. The
  DUART already models this clock (D3, Task 3), so the DUART is unchanged.
- `Machine::midiIn(byte)` queues a byte on RxDA (up to 1024, A1). It enters at the line rate, 320 us
  per byte (D2). `Machine::popMidiOut(b)` pops the bytes that left TxDA, oldest first (up to 256, A2).
- **Receive channel.** The firmware receives on every channel: the System/MIDI pages show its
  defaults as "Base Channel= 01", "Status = BOTH" (Screen 4) and "MIDI Mode=OMNI" (Screen 6). A
  middle C on each of the 16 channels sounds at the same level (peak 5835 to 5844), and each
  releases on its note-off. The tests send on channel 1.
- **Defaults on the other pages.** "Prog Change= ON" (Screen 7), "System Excl= OFF" (Screen 8),
  "MIDI Loop = OFF" (Screen 9) and "Voice Muting=ON" (Screen 3).
- **What sounds.** After the boot (ROM 00, KS Grand Piano) the output is exactly 0 for as long
  as nothing is played. `90 3C 64` gives a peak of 5839 within 300 ms. `C0 05` selects ROM 05,
  "Multi Sax", on the display.
- **A note right after a program change is muted.** With "Voice Muting=ON" (the default), a note
  that arrives within about 30 ms of a program change stays silent: peak 284 when it follows at
  once, 0 at 30 ms and 2514 at 100 ms. With Voice Muting set to OFF on Screen 3, the same note
  30 ms after the change sounds (peak 2444). This is the firmware's own behaviour, not lost bytes:
  no overrun is counted, and the bytes reach the firmware in both cases.
- **Burst.** 32 note-ons and 32 note-offs queued at once (192 bytes, 61 ms on the wire) cause no
  receive overrun and no message on the display. Four seconds later the output peak is 19,
  against 32 516 in the burst.
- **MIDI out.**
  - The boot sends 62 bytes on TxDA. They are control changes in running status on channels 3
    and 1 (`B2 ...`, `B0 ...`), a pitch bend (`E0 ...`) and program changes, ending `C0 00`.
  - After that, each sound selected on the panel sends its number in running status: Up/Yes twice
    from ROM 00 sends `01`, then `02`.
  - Notes received on MIDI in send nothing out ("MIDI Loop = OFF").
  - **What each kind of selection sends** (from the boot's ROM 00, one selection each; the
    program number is sent as the decimal number shown, in hex):
    - ROM 01 (Up/Yes): `01`. ROM 55 (Bank 5, Screen 5): `32 37` (ROM 50, then 55). These are
      the data bytes only, in running status under the boot's last `C0`. No bank select.
    - INT 34 (BankSet, Bank 3, Screen 4): the stream, in this order, is `7C B0 00 00 20 00 C0 00
      1E 22`. It was one capture for the three presses, so the bytes are not attributed to single
      presses. It holds program 124 (`7C`), a bank select with MSB 0 and LSB 0 (`B0 00 00 20 00`),
      `C0 00`, then 30 (`1E`) and 34 (`22`). The boot's own bank select is `B0 00 00 20 01`: LSB 1
      is what the firmware sends for a ROM sound and LSB 0 for INT.
    - A preset (Select Seq/Preset, Bank 3, "PRESET 00 Loc=30"): nothing. A preset selection sends
      no MIDI.
- **System messages.** `ks32emu play` takes MIDI from `MidiIn` (`tools/ks32play/midi_in_win.h`).
  `MidiIn` drops status 0xF0 and up: sysex, clock and active sensing. `ks32emu render` sends only what
  `parseSmf` gives, which is channel messages. The app passes everything (A12, A24).
- **Sysex.** Found 2026-12-23 by sending bytes to the running OS and watching MIDI out and the display.
  - With "System Excl= OFF" (the default) nothing is answered. Up/Yes on that page turns it ON.
  - An Identity Request `F0 7E 7F 06 01 F7` gives `F0 7E 00 06 02 0F 06 00 00 00 00 00 03 01 F7`.
  - `F0 0F 06 00 00 00 hh ll F7`, with a message type as two nybbles, asks for a dump. Types 0x00 to
    0x27 were tried, each on a freshly booted machine with a new memory. 01 gives 415 bytes and 02
    gives 32 647 bytes, one message each: 204 bytes a program as nybbles, for 1 and 80 programs, plus 7
    framing bytes. 03 gives a 19-byte message and 5 bytes more, 04 one of 19 bytes, and 05 those of 02 and 04.
  - 06 and 07 give a 9-byte reply of type 01: `F0 0F 06 00 00 01 00 01 F7` and `... 00 00 F7`. The other
    types gave nothing.
  - The 02 dump sent back in is taken without an error, and the display goes to INT 00.

**How the selections were found.** A scratch harness (not committed) cold-booted a zero RAM image
for 3300 ms and drained MIDI out. It pressed the buttons (100 ms held, 300 ms apart), ran 500 ms
and recorded MIDI out and the display rows. It then took `ramImage()`, loaded it into a new
machine, booted 3300 ms, sent bytes with `midiIn` and ran 500 ms. Each selection was run once, and
the replays of the byte variants above once each. The firmware was run, never studied.
**Confidence for the selections.** High for the bytes and the displays of ROM 01, ROM 55 and INT
34. Not tried: other channels, the Select Sound pages after a bank select alone, and ROM sounds at
bank LSB 1 sent explicitly.

**How it was found.** The machine was booted for `kBootMs` and bytes were put on RxDA with
`Duart::receive(0, ...)`, later `Machine::midiIn`. The run recorded the peak of the output, the
display rows, `overruns(0)` and the acknowledges. The System/MIDI pages were read with
`ks32emu boot --press 3300:SYSTEM_MIDI --press <t>:SCREENn`. The firmware was run, never studied.

**Tests.** ks32_firmware_midi_rate, ks32_firmware_midi_note_sounds,
ks32_firmware_midi_burst_no_overrun, ks32_firmware_program_change_changes_display and
ks32_firmware_render_is_deterministic. The render hash is 0x2bae46b3acc34cd0 on MinGW and on MSVC.

**Confidence.** High for the channel, the rate, omni reception and the muting after a program
change.
**MAME.** Not compared.

## ESP wiring (K15)

**Fact.** DUART OP6 drives the ESP's HALT pin directly. The pin is high while OPR bit 6 is 0,
and high means halt. After reset OP6 is high, so the ESP halts at its first END. The firmware
releases it once its program is loaded.

**How it was found.**
- The first DUART write of the boot is register 15 = 0x40 (reset OPR bit 6, so OP6 is high).
  It comes just before the ESP halt-enable writes (`$1F` = 0x02, 0xFF).
- With OP6 driving HALT directly:
  - the ESP halts at reset;
  - it runs from 1036 ms on (with edges at about 900, 955 and 1036 ms);
  - the boot sends no unexpected event;
  - the ESP's serial control register is 0x63 (findings C).
- With the polarity inverted, the firmware reports "Unexpected Event ID = 33" (bad ESP chip),
  and the ESP is left halted.

**Alternatives.** The inverted polarity was rejected (event 33).
**Confidence.** High.
**MAME.** Not compared.

## RESET line (K14)

**Fact.** The OS never executes the RESET instruction during the boot: 0 calls of
`resetPeripherals()` in 10 s. The three candidates (reset every device, the DUART only, none)
give identical traces. The machine keeps "the DUART only".

**Confidence.** High that the boot does not use it. What the line resets is unobservable.

## Wait states (K9)

No evidence of wait states. No failure points to timing, and the boot clock test passes with
zero wait states.

**Confidence.** Medium.

## Unmapped accesses (K6)

With the K1 map the boot makes no unmapped access, so the "reads 0, writes ignored, traced" rule
never applies. The only unmapped window the firmware is known to use is the memory card at
0x2E0000. It touches that window only while the card detect (IP1) is low ("Memory card").

## Front panel: display and LEDs (K7)

**Fact.**
- The keypad/display board is on DUART channel B. The firmware sets it up as MR1B = 0x13
  (8 data bits, no parity), MR2B = 0x0F (2 stop bits) and CSRB = 0xEE (the K16 clocks), so a
  character is 11 bits.
- The display is 2 rows of 16 characters, addressed as positions 0x00–0x1F: row = position / 16,
  column = position % 16.
- There are 15 LEDs, numbered 0x00–0x0E. Which LED is which control is in "Front panel:
  buttons".
- There is no start-up handshake. The firmware never waits for or reads a reply from the panel
  at start-up.
- Bytes 0x00–0x7F are characters. Bytes 0x80 and up are commands, some with parameter bytes
  (table below).
- **Steady state at `kBootMs`** (Task 6): the play screen, row 0 `ROM   00        ` and row 1
  ` KS Grand Piano `. LED 8 (Select Sound) is on and the others are off. Nothing is marked
  blinking. `ks32_firmware_boot_shows_play_screen` pins this state.
- **Before Task 6** the battery read 0 and the boot ended on the low-battery warning, row 0
  `WARNING! Battery` and row 1 `low. See manual.` (the service manual's wording, PDF p12), with
  every LED off. The warning waits for a button ("Press any button to continue"); it is not
  timed. A low battery input still gives it, for example `ks32emu boot --analog BATTERY=480`.

**Command table.** "Effect" is what `Panel` does. "None" means the panel takes the parameter
bytes and changes nothing it models.

| Bytes | Effect | Evidence | Confidence |
|---|---|---|---|
| 0x00–0x7F | A character at the cursor; the cursor moves on, from column 15 of row 0 to row 1 | The boot sends " ENSONIQ KS-32  " (16 bytes) and the warning (32 bytes, breaking between "Battery" and "low" exactly at 16). Codes below 0x20 come as characters too: the first play-screen draw sends 16 bytes, mostly 0x00, after `87 10`, and a later draw sends the sound name in their place | High for 0x20–0x7E. Medium that 0x00–0x1F are characters (custom glyphs?) and not commands |
| `87 pp` | Cursor to position pp | `87 10` is always followed by 16 characters that read as row 1 (" KS Grand Piano ", "STRING ENSEMBLE "). `87 00` "INT   " `87 06` "00" builds row 0. The boot sends 0x00–0x1D only. After button presses (Task 5) the firmware also sends `87 20` with no text after it (`87 00 92 98 87 20`, around the "Store Sequences" and "Analog Tests" pages): it reads as parking the cursor off the display. It is counted in `unknown` | High for 0x00–0x1F; Low for 0x20 |
| `8C` | Blank the display; cursor to 0 | Text follows with no `87`: the 32-character warning, and "Replace edit" (then `87 10` "sound?"). The play screen drawn after `8C` writes only columns 0–7 of row 0. Without the blanking, columns 8–15 would still read "Battery" | High for the cursor; Medium for the blanking |
| `8D nn` / `8E nn` | LED nn on / off | After a button event the firmware sends `8E nn` for every nn from 0x00 to 0x0E but one, and `8D` for that one: a full refresh with one LED lit. The parameters are only 0x00–0x0E. That is 15 LEDs, the count of LED controls in `docs/reference/ks32-front-panel.md` (Edit Sound, Select Sound, Edit Seq/Preset, Edit Track, Select Seq/Preset, Track 1–8, Replace Track Sound, System/MIDI) | High for 15 LEDs. Medium for which of the two is "on" (one `8D` against fourteen `8E` reads as one LED lit) |
| `8F nn` | LED nn blinks | Seen in two screens, on LEDs 0x0A and 0x00, mostly a few commands after `8D` on the same LED (`8D 0A` ... `8F 0A`): a third LED state. Blinking is a reading, not a proof | Low |
| `90` ... `91` | Characters written between them are marked blinking (`PanelState::blink`), and any earlier mark ends | Left and Right within a page send only the new field (`87 0E 88 00 90 "01" 91`) and nothing for the one they leave, on every page with two or more fields, so `90` must end the old mark (or two fields stay marked while Up/Yes changes only the last). The pair brackets exactly the value field of the parameter being edited ("+00" after "Master Tune= ", "99" after "Vol=", "ON  "). The same field is redrawn elsewhere without it. Whether the panel blinks, underlines or inverts it is not known | Medium that it marks the edit field; High that only one is marked at a time; Low that it is blinking |
| `80` | None | The first byte of all, at 549 ms, followed by a 16 ms pause before anything else. It reads as a reset | Unknown effect |
| `94 xx` | None | Sent once, as `94 FF`, right after `80`. Whether FF is its parameter or a command of its own is not settled; neither changes the model | Low |
| `93` + 9 bytes | None | Sent once in the boot. The last 8 bytes read as a 5-column bitmap of a note glyph (a stem in one column, the head at the bottom left), so it is likely a custom-character definition. Which code it defines is unknown. The bytes are taken as parameters | Low |
| `81`, `83` | None | In the boot only: `81 83` before the start-up logo, `83` after it | Unknown effect |
| `92`, `98` | None | Always the pair `92 98`, after `8C` or `87 00`, before a screen is drawn or redrawn | Unknown effect |
| `88 nn` / `89 nn` | Save the cursor in slot nn / move it back there (Task 5) | Seen with nn = 00 and 01. A value redrawn after Up/Yes comes as `89 00 88 00 90 "02" 91`, with no `87`: "Location = " `87 1B 88 00 90 "01" 91`, then `89 00 88 00 90 "02" 91`; "Time Signature =" ... `87 10 88 00 90 "04" 91`, then `89 00 88 00 90 "05" 91`. Without the restore "02" lands after "01" ("Location = 0102") and the Transpose page writes "+0" over "PRESET" in row 0. The name page uses slot 01: `87 10 88 01` "Sequence-01     " `89 01` "S" | Medium. Slots 02 and up are not seen and are counted in `unknown` |
| `85 pp` | None (Task 5) | Seen once, as `89 01 "S" 85 10 86 01` on the "New name =" page, where the first letter of the name is being edited: pp = 0x10 is that letter's position. Read as a one-parameter command (a cursor or underline at pp?). If 0x10 were text, a character 0x10 would land in row 0 | Low |
| `86 nn` | None | `86 00` and `86 01` (after `85 10` on the name page): an on/off parameter? | Low |
| `95 03` | None | Seen twice, in "Global Bend= " `95 03` "02". Taken as a one-parameter command like `94`. If `95` took no parameter, 0x03 would be a character in column 13 of row 1 | Low |
| other 0x80–0xFF | Counted in `PanelState::unknown` | None seen | — |

Two choices are not settled by evidence and are marked `// DECISION K7`. Past position 0x1F the
cursor wraps to 0 (the firmware never writes there). Out-of-range parameters (`87` ≥ 0x20, LED
≥ 0x0F, `88`/`89` slot ≥ 2) are counted in `unknown` and ignored.

**How it was found.** Scratch runs printed channel B's bytes with their times and the
channel-B DUART accesses. The firmware was run, never studied.
- **Start-up sequence.**
  - From 549 ms to 603 ms the firmware sends each byte on its own: CRB = 0x04 (enable the
    transmitter), the THRB write, SRB polled until 0x0C (TxRDY and TxEMT), then CRB = 0x08.
  - At 598 ms it sets channel B up again (CRB 0x20, 0x30, 0x40, 0x50, 0x10, MR 0x13 0x0F,
    CSRB 0xEE, CRB 0x05), then sends `93` with its 9 bytes, `81` and `83`.
  - At 603 ms IMR = 0x2B enables RxRDYB, and from then on the 1 ms tick sends at most one byte
    per tick.
  - The logo goes out at one character per 50 ms (604–1608 ms), then `83` at 1658 ms. `8C` and
    the warning follow from 1884 ms at one character per ms; the last byte is at 1916 ms.
- **No handshake.**
  - Before 603 ms the firmware reads SRB only while it waits for TxEMT, and it never reads RHRB.
  - A byte injected at 549.5 ms (0x00, 0x80 or 0xFF) stays in the FIFO, which shows in the SRB
    values (0x05, 0x0D), and is ignored. The receiver reset at 598 ms discards it. The stream is
    unchanged, bytes and times.
  - Each of the 256 single bytes injected at 700 ms or at 2000 ms is read by the RxRDYB
    interrupt (ISR 0x20, then SRB, then RHRB) and changes nothing that is sent.
  - A count of executed instructions after each single byte at 2000 ms falls into three classes:
    0x00, 0x01–0x7F and 0x80–0xFF. The receive path stores a byte without acting on it alone.
- **Screens for the command table.** The boot alone uses only `80`, `94`, `93`, `81`, `83`,
  `8C` and text. The other commands were seen in scratch runs that dismissed the warning with a
  two-byte event: one of most bytes from 0x84 to 0xFF, then 0x00, on RxB. Single bytes and
  the 0x80–0x83 starts do nothing. Task 5 decodes these events as button presses ("Front panel:
  buttons").
- **The `ks32emu boot --display-only` view of the boot** (rows printed on each change, trimmed):

  ```
  861 | E              |
  ...
  1508 | ENSONIQ KS-32  |
  1884 |                |
  1885 |W               |
  ...
  1916 |WARNING! Battery|
  1916 |low. See manual.|
  ```

  Where the logo lands depends on the cursor after `80`...`83`, whose effect is unknown. The
  model puts it on row 0. The steady state does not depend on it, because `8C` blanks and homes.

**Confidence.** High for the channel, the 2 x 16 geometry, positioning, text and the 15 LED
numbers. High that there is no handshake. Medium to Low for the rest, per row above.
**MAME.** Not compared.

## Front panel: buttons (K7)

**Fact.**
- **Byte forms.** The panel sends a button event as two bytes on RxDB (channel B):
  - a press is `code | 0x80`, then `00`;
  - a release is `code`, then `00`.

  The controls found have codes 0x04–0x39. A single byte does nothing; the `00` completes the
  event.
- **Held.** A button is held from its press to its release, and the firmware tracks it:
  - Holding Down/No repeats it: ROM 55 goes to 52 in 1 s and to 47 in 2 s. `0C 00` stops the
    repeat, but `0C` alone does not, and a second `8C 00` counts as a new press.
  - Holding Bank 9 and pressing Screen 1, 9 or 0 opens the service screens: the version, the
    reinitialize prompt and Analog Tests (service manual PDF p4, p5 and p13). If Bank 9 is
    pressed and released first, Screen 1 does nothing on the "Store Sequences" page.
  - The firmware sees both bytes of a quick tap. A press and a release queued in the same slot
    reach it at the line rate. They dismiss the battery warning to the same screen and LEDs as a
    100 ms press. Since Task 6 the boot ends on the play screen, so the test taps Up/Yes instead
    (ROM 00 to ROM 01), with the same result.
- **The mode button is released first.** The manual says "Press Edit Seq/Preset. While holding
  down Bank 9, press Screen 1".
  - The combination works only when Edit Seq/Preset is released before Bank 9 is pressed.
  - Holding Edit Seq/Preset through the combination gives the Locate page, at every spacing
    tried (100–500 ms).
  - So `ks32emu boot --press 3000:SELECT_SOUND --press 3500:EDIT_SEQ_PRESET --press
    3900:BANK9+SCREEN1` shows "ENSONIQ KS-32 / OS Version 3.01", and
    `--press 3500:EDIT_SEQ_PRESET+BANK9+SCREEN1` does not.
- **Event 133** ("unknown button event", PDF p11) was never raised by any byte form tried.

**Codes.** `Button` (`src/ks32/panel.h`) has these 43 codes, and the two transport codes of
"Front panel: transport buttons" (45 in all).
- "Code" is the 7-bit code; the press byte is code | 0x80.
- Each name follows the function the firmware shows for that code, checked against service
  manual Figure 2 (PDF p4) and `docs/reference/ks32-front-panel.md`.

| Control | Code | Evidence | Confidence |
|---|---|---|---|
| Bank 0–9 | 25 15 05 37 07 0F 17 27 1F 2F | In Select Sound, from ROM 55, Bank n gives ROM n5 (DRUM for 8 and 9). In Edit Sound mode Bank 0–9 open the lower label row: wave, Oct/Semi/Fine, Env1 levels, LFO, filters, Env2, a Levl/Time page (Amp), Vol/Boost (Output), effect and "Store Sounds". In Edit Seq/Preset mode they open the upper row: Locate, Loop/Countoff (Control), Click, Song, "Create SEQ/Pset", "Event Edit Track", "Quantize Track", the Mute status, effect and "Store Sequences" | High |
| Screen 0–9 | 24 14 04 36 06 0E 16 26 1E 2E | From ROM 55, Screen n gives ROM 5n. In Edit Track mode they open the pages named under the buttons: Vol/Pan, Output, KeyRange, Transpose, Chan/Prog, Status (MIDI), Pressure, SustainPedal, Timbre and Release | High |
| Track 1–8 | 10 20 18 28 11 21 08 30 | "Trk01" … "Trk08" over the track's sound. LED 1 lights, with one track LED: 2, 3, 4, 5, 10, 11, 12, 13 in track order. In Edit Track mode Track 2 switches the page to "Trk2" and lights LED 3 | High |
| Up/Yes | 0D | ROM 55 → 56; "Location = 01" → 02; time signature 04 → 05 | High |
| Down/No | 0C | ROM 55 → 54, repeating while held. It leaves the reinitialize prompt without erasing, to "Store Sequences" | High |
| Left / Right | 1D / 1C | On the edit pages (Edit Sound, Edit Seq/Preset, Edit Track, System/MIDI) they move the edit field (the `90`…`91` mark) in opposite directions and run on into the next pages. 1C steps through the fields of a page from left to right and top to bottom, then to the next page: on the SelectVOICE page, the voice select, then voice 1, 2 and 3. 1D steps back the same way. In Select Sound mode each switches between INT and ROM. Until 2026-12-31 the two names were swapped, from page order alone | High |
| Compare | 2D | On an Edit Sound page the values change (Fine "+00" → "00") and the Edit Sound LED blinks. It reaches the edit pages as Edit Sound does | Medium |
| Enter/Save | 2C | "Replace edit / sound?", as in the manual's write test (PDF p20); "Command successful!" after creating a sequence | High |
| Edit Sound | 35 | LED 0; the Bank buttons open the lower label row (above) | High |
| BankSet | 39 | In Select Sound it switches between ROM and INT (there is no card). On edit pages it does nothing, whereas 1C and 1D move the field there | Medium |
| Select Sound | 34 | From edit pages, back to the sound screen ("ROM 00 KS Grand Piano") with LED 8 | High |
| Edit Seq/Preset | 38 | LED 9; the Locate page ("SEQ 00 STOP / Bar=001 Beat=01"). The Bank buttons open the upper label row, and Bank 9 held with a Screen button opens the service screens | High |
| Edit Track | 1A | LEDs 6 and 9; "PRESET 00 Trk1 - / Vol=99 Pan=SOUND". The Screen buttons open the track pages | High |
| Select Seq/Preset | 19 | LED 1; "PRESET 00 Loc=00"; Bank n gives Loc=n0 | High |
| Replace Track Sound | 2A | LED 14 blinks over "Trk01 INT 00". It acts on the release: a release alone (`2A 00`) shows the page, and the press runs no more instructions than an unused code | Medium |
| Make Default Preset | 32 | From Select Sound: "Trk01" over the sound, LEDs 1, 2 and 10 (blinking), at the next location (Bank n then gives "PRESET 01 Loc=n1"). From Edit Seq/Preset: "Copy FROM Preset", its second function (Clone Preset) | Medium |
| System/MIDI | 0A | LED 7; "Master Tune= +00 / Global Bend= 02". Screen 1 then shows "Touch=… / Pressure=", as in the manual (PDF p20: System•MIDI, Screen 1, "Pressure=") | High |

**LEDs.** All 15 LED controls of the inventory are accounted for:

| LED | Control |
|---|---|
| 0 | Edit Sound |
| 1 | Select Seq/Preset |
| 2–5 | Track 1–4 |
| 6 | Edit Track |
| 7 | System/MIDI |
| 8 | Select Sound |
| 9 | Edit Seq/Preset |
| 10–13 | Track 5–8 |
| 14 | Replace Track Sound |

Confidence: High for the tracks and for LEDs 0, 1, 7, 8 and 9; Medium for 6 and 14.

**Open.**
- **Record, Stop and Play were not found here.** Plan 7 Task 3 found Play (09) and Stop/Continue
  (29) by MIDI out; Record is still not found ("Front panel: transport buttons").
  - Codes 0x00–0x03, 09, 0B, 12, 13, 1B, 22, 23, 29, 2B, 31, 33, 3A and 3B show nothing on any
    screen tried. The screens were the sound screen, Edit Sound and Edit Seq/Preset pages,
    Select Seq/Preset, and the Locate page of a newly created sequence.
  - The instructions run in the 150 ms after each press, on the Edit Seq/Preset page, set a few
    codes apart from the rest. The baseline, code 0x00, is about 89 190:
    - 09 and 29 run about 3 500 more. They also resend the LEDs and redraw the Locate page
      unchanged.
    - 31 runs about 140 more.
    - 02 and 3A run about 500 more.
    - 03 and 3B run about 18 more.
  - Settled by Plan 7 Task 3 (A14): 09 is Play (it sends MIDI Start, `FA`) and 29 is Stop/Continue
    (MIDI Stop, `FC`); both are in `Button`. The other codes listed here are not.
- **Bytes 0xBC–0xFF** followed by `00` act in runs like the bank and screen codes:
  - 0xBC–0xC4 act like Bank 1, 0xC5–0xD1 like Bank 2, and so on;
  - 0xF0–0xF1 act like Screen 0, and so on up to 0xFD, which acts like Screen 9;
  - 0xFE does nothing, and 0xFF acts like Select Seq/Preset.

  They are not separate controls and are not in `Button`.
- **A second byte other than `00`** after a press byte changes nothing on the display. Task 4's
  sweeps covered press bytes 0x80, 0x81, 0xC0 and 0xFF. Here, every second byte 0x01–0xFF was sent
  after each code that does nothing, from the sound screen. Task 8 found that such a pair is a key
  event, which plays a note ("Keyboard").
- **The sliders and wheels** are in "Analog inputs".

**How it was found.** A scratch harness, not committed, booted the machine and put bytes on RxB
2 ms apart. It printed the display rows and LEDs, the bytes sent and instruction counts. The
firmware was run, never studied.
- Every press code 0x80–0xFF was tapped (pressed and released) from five places: the sound
  screen, ROM 55, the Edit Sound Pitch page, the Edit Seq/Preset Locate page and Select
  Seq/Preset.
- Each mode button was followed by each Bank button, and Edit Track by each Screen button.
- Every release code 0x01–0x7F, with its `00`, was sent alone from the sound screen. Only 0x2A
  (Replace Track Sound) shows anything.
- The holds were timed: Down/No held for 1 s and 2 s, with each release form; Bank 9 held and
  tapped; Edit Seq/Preset held and tapped.

**Tests.**
- The tests are panel_button_bytes, panel_button_table, ks32_firmware_version_screen,
  ks32_firmware_release_ends_the_hold, ks32_firmware_reinit_prompt,
  ks32_firmware_analog_test_page and ks32_firmware_quick_tap_is_seen.
- Without the release bytes the four service-screen tests fail: Select Sound and Edit
  Seq/Preset stay held and block the combination.

**K16.** The buttons add no bound: four bytes sent back to back are all read at 500 kHz.

**MAME.** Not compared.
- The release form (`code`, then `00`) matches MAME's esq5505 driver, recalled from MAME, unchecked:
  press `code | 0x80, 00`, release `code & 0x7F, 00`.
- That recollection was not checked against MAME. The evidence above settles the form.

## Front panel: transport buttons (A14)

**Fact.**
- **Play is code 09, Stop/Continue is code 29.** On the Select Seq/Preset screen ("PRESET 00
  Loc=00 / Sequence-00", LEDs 1 and 2) of a cold-booted machine:
  - pressing 09 (`89 00`) sends MIDI Start, `FA`, on MIDI out while it is held;
  - pressing 29 (`A9 00`) sends MIDI Stop, `FC`.
  - Neither changes the display or the LEDs, and neither release sends anything. No clock (`F8`)
    and no Continue (`FB`) were seen in the 1.3 s watched.
- Names: the byte each sends is the only evidence. 09 is called Play because it sends Start; 29
  is called Stop/Continue because it sends Stop; the panel's Stop button shares a "Continue" label
  with Play (`docs/reference/ks32-front-panel.md`). How Continue is given (a chord or a second
  press) was not tested.
- **Record is not found.** No other code 0x00–0x7F outside `Button` changed the display, the
  LEDs or MIDI out, apart from 0x3C–0x7F, which act like the Bank and Screen buttons (as in "Front
  panel: buttons", "Open").
- These are the two codes Plan 6 singled out by instruction count (09 and 29, "Open" above): they
  act on a stopped, empty sequence without showing anything, which is why the display sweeps missed
  them.

**How it was found.** A scratch harness, not committed, ran the firmware and watched only the
display, the LEDs and MIDI out. The firmware was run, never studied.
- System/MIDI Screens 0–9 and the Edit Seq/Preset pages were read for a clock-out setting. There
  is none; the Control pages offer "Clock = INTERNAL" or "MIDI", which was left at INTERNAL.
- Select Seq/Preset already showed "Sequence-00", and Up/Yes changed nothing there, so no sequence
  was created.
- For each code 0x00–0x7F not in `Button` (85 codes), and once with no press as a control: a fresh
  machine with zero RAM was booted for `kBootMs`, Select Seq/Preset was tapped (100 ms, then 400 ms),
  MIDI out was drained, the code was held 300 ms, released, and the machine run 1000 ms more. The
  display, LEDs and MIDI out were compared with the state before the press. One pass.
- 09 and 29 were confirmed once more by the test, on the shared test machine.

**Test.** ks32_firmware_transport_codes.

**Confidence.** High for the bytes 09 and 29 send. Medium for the names. Record: not found.
**MAME.** Not compared.

## Analog inputs (K8, K13)

**Fact.**
- The analog inputs reach the OTIS POT pin through a multiplexer selected by DUART OP3..OP0.
  The pin feeds OTIS's 10-bit converter, read as PAR (page 64 and up, register 9, value in
  [15:6]).
- Every 4 ms the firmware does three things:
  - it reads PAR;
  - it writes OPR set = 0x0F, which drives OP3..OP0 low;
  - it writes OPR reset = n, so that OP3..OP0 = n.

  The next read, 4 ms later, takes input n.
- No other OPR write touches OP3..OP0. The others drive OP6 (ESPHALT, K15) and OP7 (pulsed at
  565 and 598 ms, around the panel set-up).
- **The select table.** It was found by setting one select to 0x3FF or 0, with the others at
  0x100, and watching which Analog Test reading moved. "Screen" is the Analog Test screen that
  shows the reading. The last column holds with the reference at or below 0x180.

  | Select | Input | Reading (screen) | Raw to reading |
  |---|---|---|---|
  | 0 | Pitch wheel | PW= (0) | Inverted, centred on its value at power-on: 64 there, 0 from about 0x140 above it, 127 from about 0x140 below it |
  | 1 | Pressure | Pressure= (4) | 0 up to 0x200, 50 at 0x280, 101 at 0x300, 127 from 0x380 |
  | 2 | Mod wheel | Mod= (0) | Inverted: 127 up to about 0x30, 86 at 0x100, 36 at 0x200, 0 from 0x300 |
  | 3 | Data entry slider | Knob= (2) | 0 at 0, about 0.35 per raw step, 255 from about 0x2E0. Steps of 0x10 or less do not move the display |
  | 4 | CV pedal | CV= (1) | 127 below about 0xA0 (unplugged), 0 at 0xC0-0x100, 40 at 0x180, 82 at 0x200, 127 from 0x300 |
  | 5 | Volume slider | Vol= (1) | 0 at 0, about 0.17 per raw step, 127 from about 0x2E8 |
  | 6 | Battery | Bat= (2) | raw x 255 / 1023: 125 at 0x1F8, 165 at 0x298, 205 at 0x338 |
  | 7-14 | None | None | Never selected |
  | 15 | Reference | Reference= (3) | raw / 4 |

- **The reference.** Above 0x180, the firmware subtracts (reference - 0x180) from selects 1-6
  before scaling. Bat= then wraps below 0. At or below 0x180 it subtracts nothing.
- **When each input is read.**
  - Boot: the reference at 633 ms, then the pitch wheel 8 times from 955 ms, between two reads
    of the reference. Then the cycle 0 2 3 1 0 5 4 (28 ms).
  - The battery is read once in the boot, at 1657 ms. Below a reading of about 125 the warning
    follows at 1884 ms: raw 0x1E0 warns, 0x200 does not.
  - Play screen: the same cycle, with the reference now and then.
  - Analog Test page: 0 5 4 F 6 0 2 3 1 (36 ms).
- **Smoothing.** The firmware filters the readings. After a step, the battery reading takes about
  1 s to settle, and the display is redrawn about every 120 ms.
- **Pitch-wheel centre.** The centre is the wheel's value at power-on. Booted at 0x100, PW= reads
  64 at 0x100; booted at 0x300, it reads 64 at 0x300.
- **Ranges.** `Machine::setAnalog(Analog, raw)` takes the raw conversion, 0..0x3FF (masked).
- **Slider ends.** They match the manual's table (PDF p20). Its text extraction is garbled, so
  the page was rendered as an image. Vol= reads 0 at raw 0 and 127 at 0x3FF. Knob= reads 0 at
  raw 0 and 255 at 0x3FF.
- **Not part of the path.** The DUART input port (register 13) is read regularly (58 times in the
  boot) and reads 0xFF. No reading follows it.

**Resting values (K13).** `kAnalogRest` (`src/ks32/machine.h`) holds them. The reference's value
is `kReferenceRest` (`src/ks32/machine.cpp`).

| Input | Raw | Reading | Basis |
|---|---|---|---|
| Pitch wheel | 0x200 | PW=064 | Centred: any value reads 64 when it is the power-on value. 0x200 is the converter's middle and leaves room both ways |
| Mod wheel | 0x3FF | Mod=000 | Mod wheel down. Mod= is 0 from 0x300 |
| CV pedal | 0x000 | CV=127 | Unplugged: "Unplug the CV pedal and verify that CV=127" (PDF p20). Raws below about 0xA0 read 127, apart from the pedal's travel |
| Volume | 0x3FF | Vol=127 | Maximum, so headless renders are audible |
| Data entry | 0x16E | Knob=127 | Mid of 0-255 |
| Pressure | 0x000 | Pressure=000 | No key pressed (PDF p21) |
| Battery | 0x298 | Bat=164 | Middle of 125-205 (PDF p13). Set after the boot, 0x298 settles at 165. From power-on the filter stops at 164 |
| Reference (select 15) | 0x180 | Reference=095 | Every value from 0 to 0x180 gives the same readings (0, 0x100, 0x170, 0x17C and 0x180 tried). 0x180 is the highest of them. The manual gives no Reference= value |
| 7-14 | 0 | None | Never selected (boot, play screen, Analog Test page), so any value is unobservable |

**How it was found.** Scratch harnesses, not committed, did the following:
- traced the OTIS and DUART accesses on the Analog Test page (PAR reads and OPR writes, with
  times);
- listed the select sequence in the boot, on the play screen and on the page;
- made each select drive PAR at once (K8);
- moved one select at a time: to 0x3FF and to 0 for the table, then up and down in 0x40 steps;
- read settled displays (2.5 s each) on a grid of reference values (0x080-0x3FF) by common raw
  values (0-0x3FF);
- booted with the battery from 0x100 to 0x3E0 in 0x20 steps and recorded whether the warning
  appeared;
- booted with the pitch wheel at 0x100, 0x200 and 0x300.

**Alternatives.** The DUART input port reads 0xFF throughout and no reading follows it. No other
device access and no unmapped access appears on the page.

**Conversion timing (K8).** The datasheet's 1.6 ms conversion is not modelled: PAR follows the
selected input at once. The firmware reads 4 ms after each select, so the timing cannot show.

**Confidence.** High for the path and the select table. Medium for the raw-to-reading mappings,
which were read off settled displays. Low for the reference's resting value.

**Tests.** otis_par_reads_pot_value, ks32_firmware_cold_boot_is_clean,
ks32_firmware_analog_resting_values, ks32_firmware_slider_extremes and
ks32_firmware_boot_shows_play_screen.

**MAME.** Not compared. Recalled from MAME, unchecked: MAME's esq5505
driver feeds the OTIS pot input from a table indexed by DUART output bits. The evidence above
settles the path.

## Battery RAM (K11)

**Fact.**
- The battery holds the whole 64 KB RAM (K1). `Machine::ramImage()` returns it as raw bytes, the
  CPU's view at 0xFF0000-0xFFFFFF.
- `Machine::loadRamImage(img, err)` takes an image of exactly 0x10000 bytes. A wrong size fails
  with "RAM image: expected 65536 bytes, got n" and changes nothing.
- Loading an image is a power cycle with the battery connected:
  - the CPU, OTIS, the ESP, the DUART and the panel are reset, and the 0-7 vector overlay comes
    back;
  - the RAM and the analog inputs are kept (the inputs are the player's controls, not machine
    state);
  - the next `runFrame` boots from the loaded RAM.

  A cold start is blank RAM, which is what `Machine::create` gives.
- **A boot from saved RAM is a warm start.** The firmware does not clear the RAM, and the settings
  survive. Master Tune set to +02 (System/MIDI, Up/Yes twice) still reads "Master Tune= +02" after
  a boot from the saved image. The warm boot reaches the play screen within 2 s, against 2.1 s for
  the cold boot, with no warning and no unexpected event.
- **OS v3.01 powers on to ROM 00.** From a cold or a warm start it always shows "ROM 00 / KS Grand
  Piano" with LED 8 lit, whatever was selected when the image was saved.
  - ROM 01, ROM 55, INT 34 and preset mode (PRESET 00 Loc=30) were tried (the replays are in the
    sub-bullet below; how they were run is in "How the selections were found", under MIDI in).
  - BankSet then shows INT 00, not the INT sound that was selected.
  - MIDI out after each boot ends `C0 00`, a program change to 0.
  - **Which selections a program change brings back.** After a warm boot, the bytes the firmware
    sent for the selection were put on MIDI in (`Machine::midiIn`), then 500 ms was run:
    - ROM 01: the data byte alone (`01`) does nothing (the display stays on ROM 00). `C0 01`
      brings back "ROM 01 / Jazzy's Organ".
    - ROM 55: `32 37` alone does nothing. `C0 32 37` and `C0 37` bring back "ROM 55 / Specialty
      Pipes".
    - INT 34: the whole recorded stream (`7C B0 00 00 20 00 C0 00 1E 22`) brings back "INT 34 /
      Soprano Sax", and so does `B0 00 00 20 00 C0 22`. `C0 22` alone gives "ROM 34 / Tine-O-Might":
      without the bank select, the sound comes back as ROM.
    - A preset (PRESET 00 Loc=30): nothing is sent, so nothing can come back. `C0 00` leaves
      ROM 00. The display shows `*EMPTY SEQ/PSET*` for it.
    - So the replay must be a complete message with its status byte (`C0`), the running-status
      data byte is not enough after a boot. A ROM selection needs only `C0 pp`. An INT selection
      needs `B0 00 00 20 00` before the `C0 pp`. The preset, and whether a sequence or track was
      current, is not restored by MIDI.

  So the selected sound is not part of what the battery restores (ruling T8-1).
- **There is no power-fail save.** A level-7 interrupt forced before saving the image gives
  "Unexpected Event ID = 139" (unused vector), and the warm boot still shows ROM 00. The firmware
  has no handler there that could store its state as the power fails.
- **Repeated short power-ons reinitialize the RAM** (ruling T8-2). This is the manual's system
  reset sequence (PDF p5): turn the unit off and on slowly, at 2 s intervals, seven times, and the
  eighth power-on reinitializes.
  - The image was booted again and again for 1 s each, each run's RAM feeding the next. After the
    6th short power-on, the next boot reinitializes the RAM: Master Tune falls back to +00.
  - At 2 s per power-on, the warm boot reaches the play screen and the count clears. Ten cycles
    keep +02.
  - The manual's "eighth time" against the 7th boot seen here is a matter of how the power-ons
    are counted, not of the mechanism.
  - This is the real unit's behaviour, and the emulator adds no workaround. With
    `ks32emu --ram`, many `boot --ms` runs of under about 2 s, each written back, will
    reinitialize the RAM.
- **`ks32emu --ram <file>`** (boot, render and play):
  - it loads the file if it exists;
  - a wrong size gives `error: RAM image: ...` and exit 2;
  - it writes the RAM back on a clean exit: boot and render at the end, play on `q` (not on
    Ctrl+C).

**How it was found.** Scratch harnesses, not committed, saved `ramImage()` after button presses.
They booted fresh machines from the image and read the display, MIDI out and the RAM itself: the
count of non-zero bytes every 5 ms of the boot, and the byte differences against a cold boot. The
firmware was run, never studied.

**Tests.** ks32_machine_ram_image_size_checked, ks32_firmware_ram_image_keeps_settings.

**Confidence.** High.
**MAME.** Not compared.

## Memory card (K10)

**Fact.**
- **DUART IP1 is the card detect, active low.** The slot is empty, so IP1 is high. That is the
  DUART's reset level, and the `Machine` constructor sets it explicitly. With IP1 high the
  firmware never touches the card window.
- **With IP1 low, the firmware probes the card,** in the boot and on a card operation. It reads
  0x2E0001 and 0x2E0003, writes 0xFF to 0x2E0001 and reads it back. That window is not modelled,
  so it reads 0 (K6). The boot still ends on the play screen with nothing about a card on the
  display, and a copy to the card is refused: "SORRY! Install a RAM card first."
- **The empty slot, step by step:**
  1. Edit Sound, then Bank 9: "Press ENTER to Store Sounds".
  2. Enter: "Storage Type = MEMORY CARD".
  3. Enter: "Operation = COPY INT TO CARD A".
  4. Enter: "SORRY! Install a RAM card first." for 1.5 s, then the page returns to "Press ENTER
     to Store Sounds".

  No access falls outside the K1 map.
- **The card itself is not emulated** (design open item E). That covers the window at 0x2E0000
  (odd bytes; its extent is unknown), the card RAM, and the card's low-battery warning. The
  manual says that warning, when a card is in, "is referring to the battery in the card" (PDF p12
  and p29).
- **The input port.** The firmware reads it about every 28 ms, and it reads 0xFF:
  - bit 7 is 1;
  - bit 6 is IACK;
  - IP5..IP2 carry the serial clocks.

  The firmware never reads IPCR, and ACR (0x30, then 0x60) enables no input-change interrupt.
- **IP0 has no observable effect.** Low from power-on or after the boot, it changes neither the
  boot, the play screen, BankSet nor the release of a note (so it is not the sustain pedal). It
  rests high. The foot switches (PDF p19) are not found.

**How it was found.** Scratch harnesses, not committed:
- set IP0 and IP1 low, apart and together, from power-on and after the boot;
- traced the unmapped accesses, the DUART reads by register and the RAM accesses by window (a
  scratch copy of the machine);
- walked the Store Sounds pages.

After the K1 RAM probe, every RAM access in the boot and on the play screen is in
0x000000-0x00FFFF or 0xFF0000-0xFFFFFF. Nothing touches the mirrors at 0x010000-0x03FFFF.

**Test.** ks32_firmware_card_slot_empty.

**Confidence.** High that the slot reads empty and that IP1 low starts the card probe. Medium that
IP1 is the card-detect line itself, which follows from that behaviour.
**MAME.** Not compared.

## Keyboard (K12)

**Fact.**
- **The local keyboard rides the panel link** (DUART channel B, RxB) and shares the buttons' 7-bit
  code space. The second byte tells them apart: 00 makes a button event, a nonzero byte makes a
  key event.
  - Key down: `code | 0x80`, then the strike value (1-0x7F).
  - Key up: `code`, then a nonzero value.

  The firmware plays the note and sends it on MIDI out as note = code + 28, so code 0x20 is middle
  C (0x3C).
- **The 76 keys** are E1 to G7: MIDI notes 28-103, codes 0-75. That is the span of a 76-note
  keyboard. The firmware also plays codes 76-127 (notes up to 155), but no key sends them, and
  `Panel::key` ignores notes outside 28-103.
- **Velocity.** The strike value goes through the firmware's touch curve: the "Touch=" setting on
  System/MIDI Screen 1, at its default. Measured as the MIDI out velocity of middle C:

  | Strike value | 1-4 | 8 | 16 | 32 | 48 | 64 | 80 | 96 | 112 | 127 |
  |---|---|---|---|---|---|---|---|---|---|---|
  | MIDI out velocity | 1 | 2 | 2 | 4 | 9 | 20 | 33 | 58 | 90 | 127 |

  - Values of 0x80 and up give erratic velocities (160 gives 15, 200 gives 1, 255 gives 127), so
    `Panel::key` clamps the value to 1-127.
  - The service manual says the keyboard times the gap between a key's back and front contacts
    (PDF p14). How the strike value relates to that time (inverted, scaled) is not known.
    `key()` takes the value as the firmware reads it.
- **The release value** is sent on MIDI out as the note-off velocity, through a similar curve:
  64 gives 20 (0x14) and 127 gives 127.
- **Mono pressure** is analog input 1 (K8, `Analog::Pressure`). There is no per-key pressure.
- **Task 5's unnamed codes are not key events.** A press code followed by 00 is a button event,
  whatever the code. Task 5's note that "a second byte other than 00 after a press byte does
  nothing" holds for the display only: every such pair plays a note.
- **The cables.** The keyboard's cables go to the main board (PDF p5), not to the keypad/display
  board. So whatever scans the keys puts its events on the same RxB line as the panel, or passes
  them through the panel. The firmware cannot tell which, and neither can the emulation.
- `Machine::key(note, down, velocity)` queues the two bytes through `Panel::key`. They reach RxDB
  from the next slot at the line rate, in order with the buttons.

**How it was found.** Scratch harnesses, not committed:
- From the play screen, a sweep sent every first byte 0x00-0xFF with the second bytes 00, 01, 40
  and 7F, and measured the output peak. Every byte of 0x80 and up sounds with a nonzero second
  byte; bytes below 0x80 do not.
- Release forms were tried on a sustaining organ (ROM 50). `code, 40` and `code, 01` release the
  note, `code, 00` does not, and `code | 0x80, 00` is the button.
- The pitch of codes 18-78 was measured on Pulse Wave (ROM 66), and five codes again on the piano.
  Matched against MIDI notes by autocorrelation, note = code + 28 within 0.5 semitone. MIDI out
  confirms the mapping exactly.

**Tests.** panel_key_bytes; ks32_firmware_key_sounds (middle C sounds and goes out as `90 3C 7F`,
`80 3C`; the lowest and highest keys go out as notes 0x1C and 0x67).

**Confidence.** High for the byte forms, the note mapping and the path. Medium for the 76-key
range: the firmware accepts more, and the range rests on the manual's 76 keys and the E-to-G
span. Low for what the strike value is physically.
**MAME.** Not compared. Recalled, unchecked: MAME's esq5505 driver sends keyboard notes over the
panel serial line for the SQ-1 family.

## Line-A and TRAP use

The firmware uses line-A opcodes and TRAPs as calls. Counts up to 2900 ms of Task 3's boot, which
ended on the battery warning:

- vector 10 (line A): 5236;
- TRAP #2 to #12 (vectors 34–44): 292, 10, 302, 0, 17, 2380, 436, 13, 18, 1, 69.

They are not faults:
- the boot carries on after each one;
- no fault vector is taken;
- the stack pointer at the idle STOP is the same at 2.9 s and at 10 s, so every one returns.

`ks32_firmware_boot_takes_no_fault_vectors` prints the line-A count; Plan 5 ruling R15 says it
is not asserted.
