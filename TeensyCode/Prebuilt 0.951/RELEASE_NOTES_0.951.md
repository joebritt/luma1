# Luma-1 Teensy firmware 0.951

Changes since 0.945. Firmware file: `Prebuilt 0.951/v0951_Luma1.ino.hex`. Flash it with the Teensy Loader as usual.

## Highlights

- **Sequencers can switch patterns, voice banks and pattern banks over MIDI** (DIN-5 or USB). This uses standard Bank Select and Program Change, so it works from any sequencer without custom SysEx.
- **Sample import with the MIDI Sample Dump Standard (SDS)**, from the front panel. Works with old sample editors and samplers on Windows, Mac, Atari and Amiga.
- **Luma.tools can read the bank names on the SD card and rename pattern banks.**

## New: control from a sequencer (menu 79)

**Menu 79, "MIDI Prog Change":** 00 = off (default), 01 = on. The Luma-1 listens on its MIDI channel (menu 80), on the ports that MIDI Notes IN (menu 82) lets in.

Send Bank Select (CC 0) to choose what the next Program Change does, then send Program Change 0–99. Values 100–127 are ignored.

| CC 0 | Program Change 0–99 does |
|---|---|
| 0, or no CC 0 sent | **Selects pattern 00–99**, just like typing two digits on the keypad. While playing, the new pattern starts when the current one ends. Ignored while CHAIN is on or while recording. |
| 1 | **Loads voice bank 00–99** from the SD card. |
| 2 | **Loads pattern bank 00–99** from the SD card, like menu 02. The Z-80 restarts. If the sequencer is playing, playback stops. Ignored while recording or while a menu is open. |

The Luma-1 remembers the CC 0 value until the next one arrives. When you change voice banks on the front panel, it now sends CC 0 = 1 followed by the Program Change, so a sequencer can record the change and play it back.

> **Behaviour change:** before this release, a Program Change always loaded a voice bank. Now Program Change does nothing unless menu 79 is on, and loading a voice bank needs CC 0 = 1 first.

> Pattern select depends on Z-80 ROM v3.1 (LM131ALL.BIN), the standard Luma-1 ROM.

## New: SDS sample receive (menu 74)

This imports one sample into any voice with the MIDI Sample Dump Standard. It runs entirely from the front panel; you don't need Luma.tools. It's tested with AKAISDS on the Mac sending generic SDS.

1. Press **MENU**, then **7 4**. Choose a mode and press **PLAY/STOP**:
   - **00 Keep pitch.** The sample is converted to 24 kHz and plays at its original pitch with the pitch knob centred.
   - **01 Raw.** Every source sample is kept unchanged, so the pitch depends on the source sample rate. A 44.1 kHz sample plays lower, but more of a long sample fits.
   - **02 Lo-fi.** The sample is converted to 12 kHz, so twice as much sound fits: about 2.7 s, or 1.4 s on Toms and Congas. It sounds grittier and plays **an octave high**, so turn the voice's pitch down.
2. **Tap the drum key** of the voice you want to replace. The display shows "Waiting for dump...".
3. **Send the sample from the computer or sampler.** The LINK display counts up to 99 %.
4. When the display shows **DONE**, tap another drum key to receive the next sample, or press PLAY/STOP to exit. Pressing PLAY/STOP while it's waiting cancels.

Details:

- **Formats:** accepts every bit depth from 8 to 24-bit, any sample rate and any SysEx channel. Stereo is mixed to mono.
- **Handshaking:** works with senders that use it (the Luma-1 answers ACK/NAK) and with senders that don't.
- **Names:** the sender's sample name is used if it sends one. Loop points are ignored.
- **Length:** up to 32768 samples, or 16384 on Toms and Congas. Longer samples are cut off at that point.
- **Saving:** the sample is loaded into the voice and saved to STAGING, like any other sample import.
- **SysEx routing:** while menu 74 is waiting, all incoming SysEx goes to the SDS receiver, whatever menu 85 is set to.

## Luma.tools and SysEx

- **New SysEx command 6, "bank list."** Returns the names of all 100 voice banks or pattern banks on the SD card and shows which slots are in use. The reply also includes the active bank, the menu 79 setting and the MIDI channel.
- **New SysEx parameter 0x0A:** read or change the menu 79 setting.
- **Renaming pattern banks:** the name utility command (type 0x01) now renames a pattern bank's file on the SD card. Names can be up to 23 characters. Voice banks could already be renamed this way.
- **Longer names when saving:** pattern banks saved over SysEx can now have names up to 23 characters; before, the limit was 6. The old full-path format still works.

## Fixes

- **Saving a pattern bank into an empty SD slot** now creates the slot's folder if it's missing. Before, that save could fail silently.
- **Requesting an unknown SysEx parameter** now returns 0xFF instead of a random value.

## Known limitations

- **Menu number change:** SDS receive was menu 12 in the 0.950 test build. It is now menu 74.

## Version history

- **0.946:** Program Change selects patterns; adds menu 79.
- **0.947:** Bank Select (CC 0) chooses between patterns, voice banks and pattern banks.
- **0.948:** SysEx bank list for Luma.tools.
- **0.949:** extra fields in the bank list reply, SysEx parameter 0x0A, fix for the unknown-parameter reply.
- **0.950:** SDS sample receive (menu 12).
- **0.951:** SDS moves to menu 74 and gains the 12 kHz lo-fi mode; pattern banks load while playing; pattern bank rename and longer names; empty-slot save fix.
