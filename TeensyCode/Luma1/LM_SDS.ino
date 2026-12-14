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
    MIDI Sample Dump Standard (SDS) import -- Luma-1 glue: MENU 74 UI, MIDI ports, loading the voice.
    The decoding is done by the portable core in LM_SDS_core.cpp.
*/

#include "LM_SDS.h"
#include "LM_LUI.h"
#include "LM_Voices.h"


DMAMEM uint8_t sds_out_buf[SDS_MAX_OUT_SAMPLES];        // u-law result, set_voice() pads it out to 32K itself

#define SDSUI_SELECT        0                           // "Tap Drum"
#define SDSUI_WAIT          1                           // armed, waiting for / receiving the dump
#define SDSUI_DONE          2                           // loaded, tap another drum or PLAY/STOP
#define SDSUI_ERROR         3                           // failed, tap another drum or PLAY/STOP

int       sdsui_state = SDSUI_SELECT;
uint16_t  sds_target_voice = 0;
uint8_t   sds_mode = SDS_MODE_KEEP_PITCH;
int       sds_last_pct = -1;

char      sds_vname[32];                                // voice / file name we stored
char      sds_textbuf[64];
char      sds_textbuf2[64];
char      sds_textbuf3[64];
const char *sds_error_msg = "";


/* ---------------------------------------------------------------------------------------
    MIDI
*/

// send F0 7E cc sub kk F7 back to the sender (ACK / NAK / CANCEL)

void sds_send_reply( uint8_t sub_id, uint8_t chan, uint8_t pkt, uint8_t port ) {
  uint8_t m[6] = { 0xf0, 0x7e, (uint8_t)(chan & 0x7f), sub_id, (uint8_t)(pkt & 0x7f), 0xf7 };

  if( port == SDS_PORT_DIN ) {
    midiDIN.sendSysEx( sizeof(m), m, true );                    // true -> array already has F0/F7
    midi_din_out_event();
  }
  else {
    usbMIDI.sendSysEx( sizeof(m), m, true );
    usbMIDI.send_now();                                         // don't sit in the USB buffer, sender is waiting
    midi_usb_out_event();
  }
}


bool sds_is_listening() {
  return sds_listening();
}


// USB serial log, to diagnose senders that don't work: shows the header we accept and the first few
// messages we can't use while waiting for one.

static int sds_ignored_logged = 0;

void sds_midi_in( const uint8_t *d, int len, uint8_t port ) {
  int before = sds_status()->state;

  sds_rx( d, len, port, millis() );

  const sds_status_t *s = sds_status();

  if( (before == SDS_WAIT_HEADER) && (s->state == SDS_RECEIVING) ) {
    Serial.printf("SDS: header from %s, ch %d, sample %d, %d bits, %.1f Hz, %lu frames%s\n",
                  (port == SDS_PORT_DIN) ? "DIN-5" : "USB", s->chan, s->sample_number, s->bits, s->rate_hz,
                  (unsigned long)s->length, s->extended ? " (extended)" : "");
  }
  else if( (s->state == SDS_WAIT_HEADER) && (len > 0) && (sds_ignored_logged < 8) ) {
    sds_ignored_logged++;
    Serial.printf("SDS: waiting for header, ignored %s chunk, %d bytes:", (port == SDS_PORT_DIN) ? "DIN-5" : "USB", len);
    for( int i = 0; (i < len) && (i < 8); i++ )
      Serial.printf(" %02x", d[i]);
    Serial.printf("%s ... %02x\n", (len > 8) ? " .." : "", d[len-1]);
  }
  else if( (before == SDS_RECEIVING) && (s->state == SDS_RECEIVING) && (s->packets_bad + s->packets_missing > 0) &&
           (sds_ignored_logged < 16) ) {
    sds_ignored_logged++;
    Serial.printf("SDS: %lu bad / %lu missing packets so far\n", (unsigned long)s->packets_bad, (unsigned long)s->packets_missing);
  }
}


/* ---------------------------------------------------------------------------------------
    Menu
*/

char *handle_val_sds_mode( uint8_t val, bool val_is_valid ) {
  if( val_is_valid ) {
    switch( val ) {
      case SDS_MODE_KEEP_PITCH: return (char*)"Keep pitch (24k)";
      case SDS_MODE_RAW:        return (char*)"Raw, no resample";
      case SDS_MODE_LOFI:       return (char*)"Lo-fi 12k, 2x len";
    }
  }
  return (char*)"SDS Mode";
}


static uint32_t sds_mode_rate() {
  switch( sds_mode ) {
    case SDS_MODE_RAW:    return SDS_OUT_RATE_RAW;
    case SDS_MODE_LOFI:   return SDS_OUT_RATE_LOFI_HZ;
    default:              return SDS_OUT_RATE_HZ;
  }
}


static void sds_arm( uint16_t voice ) {
  int max_len = ((voice == STB_TOMS) || (voice == STB_CONGAS)) ? 16384 : SDS_MAX_OUT_SAMPLES;

  sds_target_voice = voice;
  last_drum = voice;                                            // keep "last drum" in sync with what we're loading
  sds_last_pct = -1;

  sds_start( sds_out_buf, max_len, sds_mode_rate(), sds_send_reply );
  sds_ignored_logged = 0;

  z80_bus_write( PATT_DISPLAY, voice_num_map[(voice & 0xf) - 4] );     // PATT shows the target voice
  z80_bus_write( LINK_DISPLAY, 0xff );                                 // LINK shows % received, blank for now

  Serial.printf("SDS: waiting for dump into %s (%s, max %d samples)\n", stb_2_name(voice),
                handle_val_sds_mode( sds_mode, true ), max_len);
}


static void sds_commit() {
  const sds_status_t *s = sds_status();

  if( s->name[0] )
    snprintf( sds_vname, sizeof(sds_vname), "%s", s->name );
  else
    snprintf( sds_vname, sizeof(sds_vname), "SDS_%05d", s->sample_number );

  Serial.printf("SDS: done. %d bits, %.1f Hz, %d ch, %lu frames in -> %d bytes out%s, %lu bad / %lu missing packets\n",
                s->bits, s->rate_hz, s->channels, (unsigned long)s->frames_in, s->out_len,
                s->truncated ? " (TRUNCATED)" : "", (unsigned long)s->packets_bad, (unsigned long)s->packets_missing );

  set_voice( sds_target_voice, sds_out_buf, s->out_len, sds_vname );   // loads the voice board and saves to STAGING

  z80_bus_write( LINK_DISPLAY, 0x99 );
  beep_success();
}


bool logic_ui_sds( uint8_t lastkey, uint8_t mode ) {
  uint16_t v;
  const sds_status_t *s;

  sds_mode = (mode <= SDS_MODE_LOFI) ? mode : SDS_MODE_KEEP_PITCH;

  switch( sdsui_state ) {
    case SDSUI_SELECT:
                    v = key_2_stb( lastkey );
                    if( v != 0 ) {
                      sds_arm( v );
                      sdsui_state = SDSUI_WAIT;
                    }
                    else if( lastkey == KEY_PLAY_STOP ) {
                      return true;
                    }
                    break;

    case SDSUI_WAIT:
                    sds_poll( millis() );
                    s = sds_status();

                    if( (lastkey == KEY_PLAY_STOP) || (lastkey == KEY_MENU_LUMA) ) {     // cancel
                      sds_stop();
                      Serial.printf("SDS: cancelled\n");
                      sdsui_state = SDSUI_SELECT;
                      return true;
                    }

                    if( s->state == SDS_COMPLETE ) {
                      if( s->out_len > 0 ) {
                        sds_commit();
                        sdsui_state = SDSUI_DONE;
                      }
                      else {
                        sds_error_msg = "Empty sample";
                        sdsui_state = SDSUI_ERROR;
                      }
                    }
                    else if( s->state == SDS_FAILED ) {
                      sds_error_msg = s->error;
                      Serial.printf("SDS: failed: %s\n", sds_error_msg);
                      beep_failure();
                      sdsui_state = SDSUI_ERROR;
                    }
                    else if( (s->state == SDS_RECEIVING) && (s->percent != sds_last_pct) ) {
                      sds_last_pct = s->percent;
                      z80_bus_write( LINK_DISPLAY, dec2bcd( (s->percent > 99) ? 99 : s->percent ) );
                    }
                    break;

    case SDSUI_DONE:
    case SDSUI_ERROR:
                    v = key_2_stb( lastkey );
                    if( v != 0 ) {                                    // another drum -> receive the next sample
                      sds_arm( v );
                      sdsui_state = SDSUI_WAIT;
                    }
                    else if( (lastkey == KEY_PLAY_STOP) || (lastkey == KEY_MENU_LUMA) ) {
                      sdsui_state = SDSUI_SELECT;
                      return true;
                    }
                    break;
  }

  return false;
}


bool display_ui_sds() {
  const sds_status_t *s = sds_status();

  switch( sdsui_state ) {
    case SDSUI_SELECT:
                    flashrate_top( 0 );
                    show_top_banner( (char*)"SDS: Tap Drum" );
                    show_middle_banner( handle_val_sds_mode( sds_mode, true ) );
                    show_bottom_banner( (char*)"PLAY/STOP to exit" );
                    break;

    case SDSUI_WAIT:
                    snprintf( sds_textbuf, sizeof(sds_textbuf), "SDS -> %s", stb_2_name(sds_target_voice) );
                    show_top_banner( sds_textbuf );

                    if( s->state == SDS_WAIT_HEADER ) {
                      flashrate_middle( FLASH_FAST );
                      show_middle_banner( (char*)"Waiting for dump..." );
                    }
                    else {
                      flashrate_middle( 0 );
                      snprintf( sds_textbuf2, sizeof(sds_textbuf2), "%d%%  %db %luHz%s", s->percent, s->bits,
                                (unsigned long)(s->rate_hz + 0.5), (s->channels > 1) ? " st" : "" );
                      show_middle_banner( sds_textbuf2 );
                    }

                    show_bottom_banner( (char*)"PLAY/STOP to cancel" );
                    break;

    case SDSUI_DONE:
                    flashrate_middle( 0 );
                    snprintf( sds_textbuf, sizeof(sds_textbuf), "DONE %s", stb_2_name(sds_target_voice) );
                    show_top_banner( sds_textbuf );

                    snprintf( sds_textbuf2, sizeof(sds_textbuf2), "%.20s", sds_vname );
                    show_middle_banner( sds_textbuf2 );

                    snprintf( sds_textbuf3, sizeof(sds_textbuf3), "%d smp%s Drum/PLAY", s->out_len, s->truncated ? " CUT" : "" );
                    show_bottom_banner( sds_textbuf3 );
                    break;

    case SDSUI_ERROR:
                    flashrate_middle( 0 );
                    show_top_banner( (char*)"SDS FAILED" );
                    show_middle_banner( (char*)sds_error_msg );
                    show_bottom_banner( (char*)"Tap Drum or PLAY" );
                    break;
  }

  return true;
}
