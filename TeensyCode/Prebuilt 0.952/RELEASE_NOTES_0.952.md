# Luma-1 Teensy firmware 0.952

Changes since 0.951. Firmware file: `Prebuilt 0.952/v0952_Luma1.ino.hex`. Flash it with the Teensy Loader as usual.

## Fixes

- **SDS dumps from hardware samplers over DIN-5 now work.** In 0.951, a long SysEx stream sent back-to-back over DIN-5 could overflow the 64-byte MIDI input buffer while the display was busy. An SDS dump from a hardware sampler was then ignored completely: the display stayed on "Waiting for dump...". The buffer is now 4 KB, and the DIN-5 input is read faster while menu 74 is waiting. USB was not affected.

  Tested with an Oberheim Prommer: choose **MIDI DUMP** on the Prommer, not SYSTEMX DUMP. One MIDI cable from the Prommer's MIDI OUT to the Luma-1's MIDI IN is enough, because the Prommer doesn't use handshaking.

- **Other long SysEx transfers over DIN-5 are more reliable too.** This includes sending a voice bank or pattern bank from a computer through a DIN-5 MIDI interface.

## Diagnostics

While menu 74 is waiting or receiving, the USB serial log now shows:

- the SDS header details: port (DIN-5 or USB), channel, sample number, bit depth, sample rate and length;
- the first few SysEx messages that were ignored while waiting for the header;
- counts of bad or missing packets.

This helps when a sender's dump isn't recognised.
