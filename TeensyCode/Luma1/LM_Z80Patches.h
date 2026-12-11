
/* ---------------------------------------------------------------------------------------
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

#ifndef LM_Z80Patches_
#define LM_Z80Patches_

void apply_z80_patches();                       // fixed patches, called at boot (e.g., remove STORE / MENU delay)

void handle_z80_patches();                      // call frequently, handles timers that change patch states


// --- Z80 Sequencer Status & Control

#define Z80_SEQ_START       true
#define Z80_SEQ_STOP        false

void z80_seq_ctl( bool start );

bool z80_sequencer_running();

void z80_patch_footswitch( bool down );         // simulate a PLAY/STOP footpedal press/release


// --- Z80 RAM variables (LM-1 ROM v3.1, LM131ALL.BIN -- other ROM versions may differ)

#define Z80_RAM_SEQ_STATUS      0xa001          // bit 0 = CHAIN on, bit 1 = RECORDING, bit 2 = PLAYING
#define Z80_RAM_CUR_PATTERN     0xa002          // currently selected pattern, binary 0-99 (NOT BCD)

#define Z80_NUM_PATTERNS        100

// Select pattern 0-99, exactly as if the user typed 2 digits on the keypad (chain off).
// If the sequencer is playing, the new pattern starts when the current one reaches its end.
// Returns false (and changes nothing) if the pattern is out of range, CHAIN is on, or RECORDING is active.

bool z80_select_pattern( uint8_t pat );

// Load pattern bank 0-99 (whole Z-80 RAM, /RAMBANKS/nn on SD) and restart the Z-80, like menu command 02.
// If the sequencer is playing it stops (the whole Z-80 RAM is replaced and the Z-80 restarts).
// Returns false (and changes nothing) if out of range, RECORDING is active, or the menu is active.

bool z80_load_pattern_bank( uint8_t bank );

#endif
