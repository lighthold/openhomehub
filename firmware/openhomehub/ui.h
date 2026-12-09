#pragma once
#include <lvgl.h>
#include <stdint.h>

// The screen (ui.cpp, ui_agent.cpp). Every function takes the LVGL lock itself and may be called from any task.

enum UiState { UI_IDLE, UI_LISTENING, UI_THINKING, UI_SPEAKING, UI_PORTAL };

void    ui_init();
void    ui_loop();                                     // from the main loop: clock card, swipe screens, agent cards
void    ui_set_state(UiState s);
UiState ui_get_state();

// --- live levels, 0..255 ---
void ui_set_speaking_level(uint8_t level);             // loudness of the reply: the mouth's sweep
void ui_set_mic_level(uint8_t level);                  // loudness of the owner: the listening rings' stroke

// --- cards and screens ---
void ui_set_weather(const char* condition, int fahrenheit);   // shown on the clock card
void ui_show_card(uint32_t ms);                        // the clock card for `ms`
void ui_alarm(bool ringing, const char* label);        // label "timer" picks the timer legend
void ui_show_face(int id);                             // jump to an idle screen (FaceId, faces.h)
void ui_set_talk_left(float minutes, float limit);     // talk-minutes screen
void ui_banner(const char* text);                      // one line under the face, e.g. while updating
void ui_camera_mark(bool on);                          // edge ring and camera icon while a picture is taken
void ui_matter_card(bool show, const char* qr, const char* code);   // Matter pairing QR and manual code; a tap closes it
void ui_pair_text(const char* text);                   // pairing with the relay (pairing.cpp), on the UI_PORTAL screen

// --- touch, each consumed when read ---
bool ui_tapped();
int  ui_swipe();                                       // +1 up, -1 down, 0 none
// A finger held on the screen: let go after 1-5 s (PRESS), still down at 5 s (LONG), 10 s on the pairing card (RESET).
// matter_accessory.cpp acts on them; without Matter a PRESS counts as a tap.
enum UiHold { HOLD_NONE, HOLD_PRESS, HOLD_LONG, HOLD_RESET };
int  ui_hold_event();

// --- the agent companion (ui_agent.cpp; the relay's device.ts sends the content) ---
void ui_set_status(const char* text);                  // what the agent is doing, under the face; "" hides it
// Approval card: the request, Allow / Deny when `buttons`, "say yes or no" when `voice`, and the seconds left.
void ui_approval(uint32_t id, const char* title, bool buttons, bool voice, int secs);
void ui_approval_done(uint32_t id);                    // closes card `id` (0: whichever is up)
int  ui_approval_answer(uint32_t* id);                 // +1 Allow, -1 Deny, 0 none
// Notifications: a short list; `show` puts the card up now. A badge counts the unseen ones and opens the list.
void ui_notify(uint32_t id, const char* title, const char* body, bool show);
void ui_notices_seen_all();
bool ui_notice_take_seen(uint32_t* id);                // one the owner just looked at, to report to the relay
bool ui_notice_tap();                                  // true when a tap went to the notification card
void ui_meeting(bool on, uint32_t secs);               // the REC mark on the top layer while a meeting records
bool ui_meeting_stop_tapped();
bool ui_idle();

// The relay's personal look: the name shown while speaking, the face colour and the accent colour. Kept in NVS.
void ui_set_look(const char* name, uint32_t faceRgb, uint32_t accentRgb);

// Shared between ui.cpp and ui_agent.cpp.
lv_color_t ui_accent();
lv_color_t ui_face_color();
lv_obj_t*  ui_mini_face(lv_obj_t* parent);             // the approval card's small listening face
bool       ui_agent_badge_shown();                     // the face glances at the badge while it is up
void       ui_agent_init(lv_obj_t* screen);
void       ui_agent_state(UiState s);
void       ui_agent_loop();
