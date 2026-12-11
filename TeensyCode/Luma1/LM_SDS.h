/*
    The Luma-1 Drum Machine Project
    Copyright 2021-2024, Joe Britt
    
    Redistribution and use in source and binary forms, with or without modification, are permitted provided 
    that the following conditions are met:
    
    1. Redistributions of source code must retain the above copyright notice, this list of conditions and the 
       following disclaimer.
    
    2. Redistributions in binary form must reproduce the above copyright notice, this list of conditions and 
       the following disclaimer in the documentation and/or other materials provided with the distribution.
    
    THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS “AS IS” AND ANY EXPRESS OR IMPLIED 
    WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A 
    PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR 
    ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED 
    TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) 
    HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING 
    NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE 
    POSSIBILITY OF SUCH DAMAGE.
*/

/*
    MIDI Sample Dump Standard (SDS) import from the Luma-1 front panel -- MENU 74.

      1. MENU, 74, choose 00 (keep pitch, resample to 24 kHz), 01 (raw, no resampling) or 02 (lo-fi, resample to
         12 kHz: twice the length fits, plays an octave up), PLAY/STOP to confirm
      2. Tap the drum key of the voice to replace
      3. Start the SDS transmit on the computer / sampler (DIN-5 or USB, any SysEx channel)
      4. When it says DONE, tap another drum to receive the next sample, or PLAY/STOP to exit

    PLAY/STOP while waiting cancels. Works with and without handshaking (Luma-1 sends ACK/NAK on the port the
    dump arrives on). The portable decoder is LM_SDS_core.cpp.
*/

#ifndef LM_SDS_H_
#define LM_SDS_H_

#include "LM_SDS_core.h"

// menu 74 values
#define SDS_MODE_KEEP_PITCH 0                           // resample to 24 kHz: plays at the original pitch, pitch knob centered
#define SDS_MODE_RAW        1                           // keep every source sample, pitch depends on the source rate
#define SDS_MODE_LOFI       2                           // resample to 12 kHz: twice the length fits, plays an octave up (tune it down)

#define SDS_PORT_DIN        0x01
#define SDS_PORT_USB        0x02

bool sds_is_listening();                                          // true while menu 74 is waiting for / receiving a dump

void sds_midi_in( const uint8_t *d, int len, uint8_t port );      // raw SysEx bytes from DIN-5 or USB

bool logic_ui_sds( uint8_t lastkey, uint8_t mode );               // menu state machine, returns TRUE when done
bool display_ui_sds();                                            // OLED screens for the above

char *handle_val_sds_mode( uint8_t val, bool val_is_valid );      // menu value text

#endif
