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

// MIDI Sample Dump Standard receiver, portable core. See LM_SDS_core.h.

#include "LM_SDS_core.h"
#include <string.h>

#define SDS_MSG_MAX             256           // longest SDS message we care about is a 127-byte data packet
#define SDS_PACKET_DATA         120
#define SDS_HEADER_TIMEOUT_MS   10000         // header received but no data at all for this long -> fail


// ---------------------------------------------------------------------------------------
// state

static sds_status_t st;

static uint8_t     *out;
static int          out_max;
static uint32_t     out_rate;                 // target rate in Hz, 0 = raw (keep every source sample)
static sds_reply_fn reply_fn;

static uint8_t      msg[SDS_MSG_MAX];         // current SysEx message, without F0 / F7
static int          msg_len;
static bool         in_msg;
static bool         msg_overflow;

static int          expected_pkt;             // next packet number we expect (0..127)
static int          last_pkt;                 // last accepted packet number, -1 = none
static uint32_t     last_rx_ms;
static bool         have_time;

// multi-channel frame assembly
static int32_t      frame_sum;
static int          frame_ch;

// resampler
static double       rs_step;                  // input samples per output sample
static double       rs_pos;                   // next output position, in input-sample units
static uint32_t     rs_n;                     // index of the input sample being added
static int32_t      rs_prev;                  // previous input sample (upsampling)
static double       rs_sum;                   // box filter accumulator (downsampling)
static int          rs_count;
static double       rs_boundary;


// ---------------------------------------------------------------------------------------
// u-law, identical to Luma.tools (G.711, WebRTC bit-exact variant), stored inverted

static int top_bit( uint32_t bits ) {
  int i = -1;
  while( bits ) { bits >>= 1; i++; }
  return i;
}

static uint8_t linear_to_ulaw( int linear ) {
  const int BIAS = 0x84;
  int mask, seg;

  if( linear < 0 ) {
    linear = BIAS - linear - 1;
    mask = 0x7f;
  } else {
    linear = BIAS + linear;
    mask = 0xff;
  }

  seg = top_bit( (uint32_t)(linear | 0xff) ) - 7;

  if( seg >= 8 )
    return (uint8_t)(0x7f ^ mask);

  return (uint8_t)(((seg << 4) | ((linear >> (seg + 3)) & 0x0f)) ^ mask);
}

uint8_t sds_linear_to_luma( int16_t linear ) {
  return (uint8_t)~linear_to_ulaw( linear );
}

int16_t sds_luma_to_linear( uint8_t stored ) {
  const int BIAS = 0x84;
  uint8_t u = stored;                                   // stored = ~G711 code, and G.711 decode works on ~code, so use it as-is
  int t = (((u & 0x0f) << 3) + BIAS) << ((u & 0x70) >> 4);
  return (int16_t)((u & 0x80) ? (BIAS - t) : (t - BIAS));
}


// ---------------------------------------------------------------------------------------
// output

static void emit( int32_t s ) {
  if( s > 32767 )  s = 32767;
  if( s < -32768 ) s = -32768;

  if( st.out_len < out_max )
    out[st.out_len++] = sds_linear_to_luma( (int16_t)s );
  else
    st.truncated = true;
}

static void resampler_reset() {
  rs_step = (out_rate == 0) ? 1.0 : (st.rate_hz / (double)out_rate);
  if( rs_step <= 0.0 ) rs_step = 1.0;
  if( (rs_step > 0.999) && (rs_step < 1.001) ) rs_step = 1.0;     // within 0.1% -> treat as same rate, no interpolation

  rs_pos = 0.0;
  rs_n = 0;
  rs_prev = 0;
  rs_sum = 0.0;
  rs_count = 0;
  rs_boundary = rs_step;
}

// one mono 16-bit input sample
static void resampler_add( int32_t s ) {
  if( rs_step == 1.0 ) {
    emit( s );
  }
  else if( rs_step < 1.0 ) {                                       // upsampling: linear interpolation
    while( rs_pos <= (double)rs_n ) {
      if( rs_n == 0 )
        emit( s );
      else {
        double frac = rs_pos - (double)(rs_n - 1);
        emit( (int32_t)(rs_prev + (s - rs_prev) * frac + (s >= rs_prev ? 0.5 : -0.5)) );
      }
      rs_pos += rs_step;
    }
    rs_prev = s;
  }
  else {                                                           // downsampling: average the inputs that fall in each output period
    if( (double)rs_n >= rs_boundary ) {
      if( rs_count )
        emit( (int32_t)(rs_sum / rs_count + (rs_sum >= 0 ? 0.5 : -0.5)) );
      rs_sum = 0.0;
      rs_count = 0;
      rs_boundary += rs_step;
    }
    rs_sum += s;
    rs_count++;
  }
  rs_n++;
}

static void resampler_flush() {
  if( (rs_step > 1.0) && rs_count ) {
    emit( (int32_t)(rs_sum / rs_count + (rs_sum >= 0 ? 0.5 : -0.5)) );
    rs_count = 0;
  }
}


// ---------------------------------------------------------------------------------------
// helpers

static void reply( uint8_t sub_id, uint8_t pkt ) {
  if( reply_fn )
    reply_fn( sub_id, st.chan, pkt, st.port );
}

static void finish_ok() {
  resampler_flush();
  st.percent = 100;
  st.state = SDS_COMPLETE;
}

static void fail( const char *why ) {
  st.error = why;
  st.state = SDS_FAILED;
}

static uint32_t get7( const uint8_t *p, int n ) {                 // n 7-bit bytes, LSB first
  uint32_t v = 0;
  for( int i = n - 1; i >= 0; i-- )
    v = (v << 7) | (p[i] & 0x7f);
  return v;
}

static uint64_t get7_64( const uint8_t *p, int n ) {
  uint64_t v = 0;
  for( int i = n - 1; i >= 0; i-- )
    v = (v << 7) | (p[i] & 0x7f);
  return v;
}

static void begin_data( uint8_t chan, uint8_t port, uint16_t num, uint8_t bits, double rate, uint32_t length, uint8_t channels, bool ext, uint32_t now ) {
  if( (bits < 1) || (bits > 28) ) {
    st.chan = chan;
    st.port = port;
    reply( SDS_REPLY_CANCEL, 0 );
    fail( "Unsupported bit depth" );
    return;
  }

  char keep_name[SDS_NAME_LEN];
  memcpy( keep_name, st.name, SDS_NAME_LEN );                    // a Name Transmit may arrive before the header

  memset( &st, 0, sizeof(st) );
  memcpy( st.name, keep_name, SDS_NAME_LEN );

  st.state          = SDS_RECEIVING;
  st.chan           = chan;
  st.port           = port;
  st.sample_number  = num;
  st.bits           = bits;
  st.bytes_per_word = (uint8_t)((bits + 6) / 7);
  st.channels       = channels ? channels : 1;
  st.extended       = ext;
  st.rate_hz        = (rate > 0.0) ? rate : (double)SDS_OUT_RATE_HZ;
  st.length         = length;

  expected_pkt = 0;
  last_pkt = -1;
  frame_sum = 0;
  frame_ch = 0;
  last_rx_ms = now;
  have_time = true;

  resampler_reset();

  reply( SDS_REPLY_ACK, 0 );                                       // tell a handshaking sender to go ahead
}


// ---------------------------------------------------------------------------------------
// message handlers (msg[] starts at 0x7E, F0/F7 stripped)

static void handle_header( uint32_t now ) {                       // 7E cc 01 sl sh ee pl pm ph gl gm gh hl hm hh il im ih jj
  if( msg_len < 12 )                                               // need at least through the length (gh = msg[11])
    return;

  uint32_t period_ns = get7( &msg[6], 3 );
  double rate = period_ns ? (1.0e9 / (double)period_ns) : 0.0;

  begin_data( msg[1], st.port, (uint16_t)get7( &msg[3], 2 ), msg[5], rate, get7( &msg[9], 3 ), 1, false, now );
}

static void handle_ext_header( uint32_t now ) {                   // 7E cc 05 05 sl sh ee rrrr ffff ggggg hhhhh iiiii jj nc
  if( msg_len < 20 )                                               // need at least through the length
    return;

  uint32_t rate_int  = get7( &msg[7], 4 );
  uint32_t rate_frac = get7( &msg[11], 4 );
  double rate = (double)rate_int + (double)rate_frac / 268435456.0;   // 28-bit fraction

  uint64_t len64 = get7_64( &msg[15], 5 );
  uint32_t length = (len64 > 0xffffffffULL) ? 0xffffffffUL : (uint32_t)len64;

  uint8_t channels = (msg_len >= 32) ? msg[31] : 1;

  begin_data( msg[1], st.port, (uint16_t)get7( &msg[4], 2 ), msg[6], rate, length, channels, true, now );
}

static void handle_name() {                                       // 7E cc 05 03 sl sh tl <tag> nl <name>
  if( msg_len < 8 )
    return;

  int idx = 6;
  int tl = msg[idx++];
  idx += tl;
  if( idx >= msg_len )
    return;

  int nl = msg[idx++];
  if( idx + nl > msg_len )
    nl = msg_len - idx;

  int o = 0;
  for( int i = 0; (i < nl) && (o < SDS_NAME_LEN - 1); i++ ) {
    char c = (char)msg[idx + i];
    bool ok = ((c >= 'A') && (c <= 'Z')) || ((c >= 'a') && (c <= 'z')) || ((c >= '0') && (c <= '9')) ||
              (c == '-') || (c == '_') || (c == '.') || (c == ' ');
    st.name[o++] = ok ? c : '_';
  }
  while( (o > 0) && (st.name[o - 1] == ' ') ) o--;               // trim trailing spaces
  st.name[o] = 0;
}

static void unpack_word( const uint8_t *p ) {
  uint32_t v = 0;
  int bpw = st.bytes_per_word;

  for( int i = 0; i < bpw; i++ )
    v = (v << 7) | (p[i] & 0x7f);

  v >>= (7 * bpw - st.bits);                                       // left-justified in the packed bytes

  int32_t s = (int32_t)v - (int32_t)(1UL << (st.bits - 1));       // 0 = full negative -> signed

  if( st.bits >= 16 ) s >>= (st.bits - 16);                       // scale to 16 bits
  else                s <<= (16 - st.bits);

  frame_sum += s;
  if( ++frame_ch >= st.channels ) {                                // full frame -> mono
    resampler_add( frame_sum / st.channels );
    frame_sum = 0;
    frame_ch = 0;
    st.frames_in++;
  }
}

static void handle_packet( uint32_t now ) {                       // 7E cc 02 kk <120> ll
  if( st.state != SDS_RECEIVING )
    return;                                                        // no header yet, ignore

  if( msg_len < 4 + SDS_PACKET_DATA + 1 )
    return;

  uint8_t kk = msg[3];
  uint8_t sum = 0;
  for( int i = 0; i < 4 + SDS_PACKET_DATA; i++ )
    sum ^= msg[i];
  sum &= 0x7f;

  last_rx_ms = now;

  if( sum != msg[4 + SDS_PACKET_DATA] ) {
    st.packets_bad++;
    reply( SDS_REPLY_NAK, kk );                                    // handshaking sender will resend it
    return;
  }

  if( (last_pkt >= 0) && (kk == last_pkt) ) {                      // resend of one we already have (our ACK got lost)
    reply( SDS_REPLY_ACK, kk );
    return;
  }

  if( kk != expected_pkt ) {                                       // gap: a non-handshaking sender lost packet(s)
    st.packets_missing += (uint32_t)((kk - expected_pkt) & 0x7f);
    frame_sum = 0;                                                 // re-align multi-channel frames at the packet boundary
    frame_ch = 0;
  }

  // Where this packet sits in the whole dump, so lost packets don't make us read the last packet's zero padding
  // (0 = full negative in SDS) as audio.

  int      words_per_pkt = SDS_PACKET_DATA / st.bytes_per_word;
  uint64_t total_words   = (uint64_t)st.length * st.channels;
  uint64_t pkt_index     = (uint64_t)st.packets_ok + st.packets_missing;
  uint64_t start_word    = pkt_index * words_per_pkt;
  uint64_t last_index    = total_words ? (total_words - 1) / words_per_pkt : 0;

  int words = 0;
  if( start_word < total_words )
    words = (int)(((total_words - start_word) < (uint64_t)words_per_pkt) ? (total_words - start_word) : words_per_pkt);

  const uint8_t *p = &msg[4];
  for( int w = 0; w < words; w++, p += st.bytes_per_word )
    unpack_word( p );

  st.packets_ok++;
  last_pkt = kk;
  expected_pkt = (kk + 1) & 0x7f;

  st.percent = total_words ? (int)((pkt_index + 1) * 100 / (last_index + 1)) : 0;
  if( st.percent > 99 ) st.percent = 99;

  reply( SDS_REPLY_ACK, kk );

  if( pkt_index >= last_index )                                    // that was the last packet of the dump
    finish_ok();
}

static void handle_message( uint32_t now ) {
  if( (msg_len < 3) || (msg[0] != 0x7e) )                          // only Universal Non-Real Time
    return;

  switch( msg[2] ) {
    case 0x01:  handle_header( now );     break;
    case 0x02:  handle_packet( now );     break;

    case 0x05:  if( msg_len >= 4 ) {
                  if( msg[3] == 0x05 )      handle_ext_header( now );
                  else if( msg[3] == 0x03 ) handle_name();
                }
                break;

    case 0x7d:  if( st.state == SDS_RECEIVING )                    // sender gave up
                  fail( "Sender cancelled" );
                break;

    default:    break;                                             // dump request, ACK/NAK echoes, loop points... ignore
  }
}


// ---------------------------------------------------------------------------------------
// public

void sds_start( uint8_t *out_buf, int max_out, uint32_t out_rate_hz, sds_reply_fn rf ) {
  memset( &st, 0, sizeof(st) );
  out      = out_buf;
  out_max  = (max_out > SDS_MAX_OUT_SAMPLES) ? SDS_MAX_OUT_SAMPLES : max_out;
  out_rate = out_rate_hz;
  reply_fn = rf;
  in_msg   = false;
  msg_len  = 0;
  have_time = false;
  st.state = SDS_WAIT_HEADER;
}

void sds_stop() {
  if( st.state == SDS_RECEIVING )
    reply( SDS_REPLY_CANCEL, (uint8_t)expected_pkt );
  if( (st.state == SDS_WAIT_HEADER) || (st.state == SDS_RECEIVING) )
    st.state = SDS_IDLE;
}

void sds_rx( const uint8_t *d, int len, uint8_t port, uint32_t now_ms ) {
  for( int i = 0; i < len; i++ ) {
    uint8_t b = d[i];

    if( !sds_listening() )
      return;

    if( b == 0xf0 ) {                                              // start of a message
      in_msg = true;
      msg_len = 0;
      msg_overflow = false;
      if( st.state == SDS_WAIT_HEADER )
        st.port = port;                                            // answer on the port the dump comes in on
    }
    else if( b == 0xf7 ) {                                         // end of message
      if( in_msg && !msg_overflow ) {
        if( st.state == SDS_WAIT_HEADER ) st.port = port;
        handle_message( now_ms );
      }
      in_msg = false;
    }
    else if( b & 0x80 ) {
      // real-time or stray status byte, ignore
    }
    else if( in_msg ) {
      if( msg_len < SDS_MSG_MAX ) msg[msg_len++] = b;
      else                        msg_overflow = true;
    }
  }
}

void sds_poll( uint32_t now_ms ) {
  if( (st.state != SDS_RECEIVING) || !have_time )
    return;

  uint32_t idle = now_ms - last_rx_ms;

  if( st.packets_ok > 0 ) {
    if( idle > SDS_DATA_TIMEOUT_MS ) {                             // sender stopped early (or announced a wrong length)
      if( st.out_len > 0 ) finish_ok();
      else                 fail( "No sample data" );
    }
  }
  else if( idle > SDS_HEADER_TIMEOUT_MS ) {
    fail( "No data after header" );
  }
}

const sds_status_t *sds_status() { return &st; }

bool sds_listening() { return (st.state == SDS_WAIT_HEADER) || (st.state == SDS_RECEIVING); }
