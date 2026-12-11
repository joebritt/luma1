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
    MIDI Sample Dump Standard (SDS) receiver -- portable core.

    No Arduino dependencies, so it can be unit tested on a desktop (see TeensyCode/tools/sds_test).
    The Luma-1 glue (menu, MIDI ports, loading the voice) is in LM_SDS.ino.

    Supported:
      - Dump Header             F0 7E cc 01 sl sh ee pl pm ph gl gm gh hl hm hh il im ih jj F7
      - Extended Dump Header    F0 7E cc 05 05 sl sh ee r r r r f f f f g g g g g h h h h h i i i i i jj nc F7
      - Data Packet             F0 7E cc 02 kk <120 bytes> ll F7
      - Name Transmit           F0 7E cc 05 03 sl sh tl <tag> nl <name> F7
      - CANCEL from the sender  F0 7E cc 7D kk F7
      - any bit depth 1..28 (8, 12, 14, 16, 20, 24, ...), any sample rate, mono or interleaved multi-channel
      - handshaking (ACK/NAK sent back on the port the dump came in on) and non-handshaking senders

    Ignored: loop points, loop point messages, dump requests, anything not SDS.

    Output: Luma-1 voice format -- 8-bit G.711 u-law, stored bit-inverted, at 24 kHz, 12 kHz (lo-fi) or the source rate (RAW),
            max 32768 samples (16384 for TOMS/CONGAS, the caller passes the limit).
*/

#ifndef LM_SDS_CORE_H_
#define LM_SDS_CORE_H_

#include <stdint.h>
#include <stdbool.h>

#define SDS_OUT_RATE_HZ         24000         // Luma-1 reference playback rate (pitch knob centered)
#define SDS_OUT_RATE_LOFI_HZ    12000         // lo-fi: half the samples, twice the length, plays an octave up at 24 kHz
#define SDS_OUT_RATE_RAW        0             // no resampling, keep every source sample
#define SDS_MAX_OUT_SAMPLES     32768
#define SDS_DATA_TIMEOUT_MS     2500          // no packet for this long after data started -> finish with what we have
#define SDS_NAME_LEN            24            // including NUL

// receiver states
#define SDS_IDLE                0             // not listening
#define SDS_WAIT_HEADER         1             // armed, waiting for a Dump Header
#define SDS_RECEIVING           2             // got header, receiving data packets
#define SDS_COMPLETE            3             // all data in, output buffer valid
#define SDS_FAILED              4             // error, see status.error

// handshake replies (SDS sub-IDs)
#define SDS_REPLY_ACK           0x7f
#define SDS_REPLY_NAK           0x7e
#define SDS_REPLY_CANCEL        0x7d
#define SDS_REPLY_WAIT          0x7c

// called by the core to send F0 7E chan sub_id pkt F7 back to the sender on 'port' (port is whatever the caller passed in)
typedef void (*sds_reply_fn)( uint8_t sub_id, uint8_t chan, uint8_t pkt, uint8_t port );

typedef struct {
  int       state;                    // SDS_xxx

  // from the header
  uint8_t   chan;                     // SysEx channel the sender used (we answer on the same one)
  uint8_t   port;                     // port the header arrived on
  uint16_t  sample_number;            // sender's waveform number
  uint8_t   bits;                     // significant bits per sample (1..28)
  uint8_t   bytes_per_word;           // 1..4
  uint8_t   channels;                 // 1 unless Extended Dump Header says otherwise
  bool      extended;                 // got an Extended Dump Header
  double    rate_hz;                  // source sample rate
  uint32_t  length;                   // sample frames announced in header

  // progress
  uint32_t  frames_in;                // sample frames received so far
  uint32_t  packets_ok;               // data packets accepted
  uint32_t  packets_bad;              // checksum failures (NAKed)
  uint32_t  packets_missing;          // gaps in packet numbering (non-handshake sender lost some)
  int       percent;                  // 0..100

  // output
  int       out_len;                  // u-law bytes written to the output buffer
  bool      truncated;                // source was longer than the voice can hold
  char      name[SDS_NAME_LEN];       // from Name Transmit, "" if none

  const char *error;                  // set when state == SDS_FAILED
} sds_status_t;


// Arm the receiver. out_buf must hold max_out bytes.
// out_rate_hz: resample to this rate (SDS_OUT_RATE_HZ, SDS_OUT_RATE_LOFI_HZ, ...), or SDS_OUT_RATE_RAW for no resampling.
void sds_start( uint8_t *out_buf, int max_out, uint32_t out_rate_hz, sds_reply_fn reply );

// Stop listening. If a dump is in progress, the sender gets a CANCEL.
void sds_stop();

// Feed raw MIDI SysEx bytes (F0 ... F7, may be split across calls). port is passed back to the reply function.
void sds_rx( const uint8_t *d, int len, uint8_t port, uint32_t now_ms );

// Call regularly: handles the end-of-data timeout.
void sds_poll( uint32_t now_ms );

const sds_status_t *sds_status();

bool sds_listening();                 // WAIT_HEADER or RECEIVING

// exposed for testing
uint8_t sds_linear_to_luma( int16_t linear );     // 16-bit signed -> Luma-1 stored u-law byte
int16_t sds_luma_to_linear( uint8_t stored );     // inverse

#endif
