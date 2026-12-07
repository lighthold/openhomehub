#pragma once
#include <lvgl.h>
#include <stdint.h>

// The idle screens a swipe steps through. The first is the Crescent face itself (ui.cpp); the others are drawn by
// faces.cpp onto one full-screen canvas in the Crescent's amber palette. The numbers are stored in NVS ("ui"/"face")
// and used by the serial command FACE n, so new screens go at the end.
enum FaceId {
  FACE_EYES = 0,   // the Crescent face (no canvas)
  FACE_ANALOG,     // hands on a minute ring, with the date
  FACE_TIMER,      // the countdown as a closing arc and mm:ss
  FACE_TALK,       // talk minutes left today, as a gauge
  FACE_DIGITAL,    // HH:MM with the seconds running round the edge
  FACE_ALERT,      // alarm screen: dim clock while quiet, flashing while an alarm or timer rings
  FACE_COUNT
};

void faces_init(lv_obj_t* parent);           // makes the hidden canvas; LVGL lock held
void faces_show(int id);                     // FACE_EYES hides the canvas
void faces_tick();                           // redraws the canvas when what it shows has changed; LVGL lock held
void faces_set_caution(bool ring, bool timer);         // alarm screen lit (ringing) or quiet; timer picks its legend
void faces_set_talk_left(float minutes, float limit);  // from the relay; minutes < 0 means not known yet

// The countdown timer. It runs whichever screen is showing; the main loop rings when it reaches zero.
void     faces_timer_set(uint32_t secs);
void     faces_timer_cancel();
bool     faces_timer_running();
int32_t  faces_timer_left_ms();              // <= 0 once it has run out and is still marked running

// Serial command SHOT: sends the canvas as "SHOT W H\n", W*H RGB565 pixels, then "\nSHOT END".
void faces_dump();
