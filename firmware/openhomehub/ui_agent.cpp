// The agent-companion part of the screen (relay/src/device.ts sends what it shows):
//   - a status line under the face with what the agent is doing (a tool call or a plan step) while it works;
//   - the approval card: a small asking face, the agent's request with Allow / Deny buttons (APPROVE_BUTTONS, the
//     P4 boards) or "say yes or no" (the minis), and the seconds left;
//   - notification cards with a badge counting the ones not yet seen; a tap on the badge pages through the list;
//   - the meeting recording mark: a red dot, REC and the elapsed time on LVGL's top layer, above every card and face,
//     for as long as the relay records. Nothing else on the screen can cover or hide it.
// Laid out for 360 px and scaled by UI_SCALE like ui.cpp. Text is OpenMono (ui_font); the relay sends only characters
// the fonts hold (relay/src/logic.ts screenText).
#include "ui.h"
#include "ui_util.h"
#include "config.h"
#include "board.h"
#include "i18n.h"
#include <math.h>

static const lv_color_t RED = lv_color_hex(0xFF3B30), GREY = lv_color_hex(0x9A9A9A);

static UiState state = UI_IDLE;

// ---------------- status line ----------------
static lv_obj_t* lblStatus;
static void status_apply() {
  bool show = (state == UI_THINKING || state == UI_SPEAKING) && *lv_label_get_text(lblStatus);
  show ? lv_obj_clear_flag(lblStatus, LV_OBJ_FLAG_HIDDEN) : lv_obj_add_flag(lblStatus, LV_OBJ_FLAG_HIDDEN);
}
void ui_set_status(const char* text) { UiLock lock; lv_label_set_text(lblStatus, text ? text : ""); status_apply(); }

// ---------------- a full-screen card with a title and a text ----------------
static lv_obj_t* make_card(lv_obj_t* scr, lv_obj_t** title, lv_obj_t** body, lv_obj_t** foot) {
  lv_obj_t* c = lv_obj_create(scr);
  lv_obj_set_size(c, SCREEN_W, SCREEN_H); lv_obj_center(c);
  lv_obj_set_style_bg_color(c, lv_color_hex(UI_BG_RGB), 0); lv_obj_set_style_border_width(c, 0, 0);
  lv_obj_set_style_radius(c, 0, 0); lv_obj_set_style_pad_all(c, 0, 0);
  lv_obj_clear_flag(c, (lv_obj_flag_t)(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE));   // taps reach the screen
  *title = lv_label_create(c);
  lv_obj_set_style_text_font(*title, ui_font(FONT_MEDIUM), 0);
  lv_obj_set_style_text_color(*title, ui_accent(), 0);
  lv_obj_set_style_text_align(*title, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_width(*title, ui_px(250));
  lv_label_set_long_mode(*title, LV_LABEL_LONG_MODE_DOTS);
  lv_obj_align(*title, LV_ALIGN_TOP_MID, 0, ui_px(70));
  *body = lv_label_create(c);
  lv_obj_set_style_text_font(*body, ui_font(FONT_SMALL), 0);
  lv_obj_set_style_text_color(*body, lv_color_white(), 0);
  lv_obj_set_style_text_align(*body, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_size(*body, ui_px(270), ui_px(130));
  lv_label_set_long_mode(*body, LV_LABEL_LONG_MODE_DOTS);
  lv_obj_align(*body, LV_ALIGN_TOP_MID, 0, ui_px(116));
  *foot = lv_label_create(c);
  lv_obj_set_style_text_font(*foot, ui_font(FONT_SMALL), 0);
  lv_obj_set_style_text_color(*foot, GREY, 0);
  lv_obj_align(*foot, LV_ALIGN_BOTTOM_MID, 0, ui_px(-50));
  lv_label_set_text(*foot, "");
  lv_obj_add_flag(c, LV_OBJ_FLAG_HIDDEN);
  return c;
}
static inline bool visible(lv_obj_t* o) { return o && !lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN); }
static inline void show(lv_obj_t* o, bool on) { on ? lv_obj_clear_flag(o, LV_OBJ_FLAG_HIDDEN) : lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN); }

// ---------------- approval card ----------------
static lv_obj_t *apCard, *apTitle, *apText, *apFoot, *apAllow, *apDeny, *apFace;
static uint32_t apId = 0, apUntil = 0;
static const char* apHint = "";           // under the request: how to answer; the seconds left follow it
static int apLeft = -1;
static volatile int apAnswer = 0; static volatile uint32_t apAnswerId = 0;
static void on_answer(lv_event_t* e) {
  if (!apId) return;
  apAnswer = (int)(intptr_t)lv_event_get_user_data(e); apAnswerId = apId;
}
// Allow is filled with the face colour, Deny is an outline: the safe answer does not look like the default.
static lv_obj_t* make_button(lv_obj_t* parent, const char* text, bool filled, int dir, int32_t x) {
  lv_obj_t* b = lv_button_create(parent);
  lv_obj_set_size(b, ui_px(112), ui_px(54));
  lv_obj_align(b, LV_ALIGN_CENTER, x, ui_px(83));     // 236..290 of the 360 px layout
  lv_obj_set_style_bg_color(b, ui_face_color(), 0);
  lv_obj_set_style_bg_opa(b, filled ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_color(b, GREY, 0);
  lv_obj_set_style_border_width(b, filled ? 0 : max<int32_t>(1, ui_px(2.5f)), 0);
  lv_obj_set_style_radius(b, ui_px(27), 0);
  lv_obj_set_style_shadow_width(b, 0, 0);
  lv_obj_t* l = lv_label_create(b);
  lv_obj_set_style_text_font(l, ui_font(FONT_SMALL), 0);
  lv_obj_set_style_text_color(l, filled ? lv_color_hex(UI_BG_RGB) : lv_color_hex(0xE6E6E6), 0);
  lv_label_set_text(l, text); lv_obj_center(l);
  lv_obj_add_event_cb(b, on_answer, LV_EVENT_CLICKED, (void*)(intptr_t)dir);
  return b;
}
void ui_approval(uint32_t id, const char* title, bool buttons, bool voice, int secs) {
  UiLock lock;
  apId = id; apUntil = millis() + (uint32_t)max(1, secs) * 1000;
  lv_label_set_text(apTitle, TXT_APPROVE_TITLE);
  lv_label_set_text(apText, title);
  show(apAllow, buttons); show(apDeny, buttons);
  // With buttons, stray taps on the card do nothing (no accidental cancel); without, a tap cancels the turn as always.
  buttons ? lv_obj_add_flag(apCard, LV_OBJ_FLAG_CLICKABLE) : lv_obj_clear_flag(apCard, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_height(apText, buttons ? ui_px(80) : ui_px(90));
  lv_obj_align(apFoot, LV_ALIGN_CENTER, 0, buttons ? ui_px(132) : ui_px(82));
  apHint = buttons ? (voice ? "" : TXT_APPROVE_TOUCH) : TXT_APPROVE_VOICE;
  apLeft = -1;
  show(apCard, true);
}
void ui_approval_done(uint32_t id) { UiLock lock; if (!id || id == apId) { apId = 0; show(apCard, false); } }
int ui_approval_answer(uint32_t* id) { int a = apAnswer; if (a) { *id = apAnswerId; apAnswer = 0; } return a; }

// ---------------- notifications ----------------
struct Notice { uint32_t id; char title[64]; char body[244]; bool seen; };
static const int NMAX = 8;
static Notice notes[NMAX];
static int nCount = 0;                    // newest last
static int viewing = -1;                  // index shown on the card, -1 = closed
static uint32_t noteUntil = 0;
static uint32_t seenQ[NMAX]; static int seenN = 0;
static lv_obj_t *nCard, *nTitle, *nBody, *nFoot, *badge, *badgeNum;
static int unseen() { int n = 0; for (int i = 0; i < nCount; i++) n += !notes[i].seen; return n; }
static void badge_apply() {
  int n = unseen();
  if (n) lv_label_set_text_fmt(badgeNum, "%d", n > 9 ? 9 : n);
  show(badge, n > 0 && !visible(nCard) && !visible(apCard));
}
static void view(int i, uint32_t ms) {
  if (i < 0 || i >= nCount) { viewing = -1; show(nCard, false); badge_apply(); return; }
  viewing = i; noteUntil = millis() + ms;
  lv_label_set_text(nTitle, notes[i].title);
  lv_label_set_text(nBody, notes[i].body);
  lv_label_set_text_fmt(nFoot, "%d/%d", nCount - i, nCount);
  show(nCard, true); badge_apply();
}
static void mark_seen(int i) {
  if (i < 0 || i >= nCount || notes[i].seen) return;
  notes[i].seen = true;
  if (seenN < NMAX) seenQ[seenN++] = notes[i].id;
}
void ui_notify(uint32_t id, const char* title, const char* body, bool showNow) {
  UiLock lock;
  for (int i = 0; i < nCount; i++) if (notes[i].id == id) return;          // sent again after hello: have it
  if (nCount == NMAX) { memmove(notes, notes + 1, sizeof(Notice) * (NMAX - 1)); nCount--; if (viewing >= 0) viewing--; }
  Notice& n = notes[nCount++];
  n.id = id; strlcpy(n.title, title, sizeof n.title); strlcpy(n.body, body, sizeof n.body); n.seen = false;
  if (showNow && state == UI_IDLE && !visible(apCard)) view(nCount - 1, 8000); else badge_apply();
}
bool ui_agent_badge_shown() { return visible(badge); }
void ui_notices_seen_all() { UiLock lock; for (int i = 0; i < nCount; i++) notes[i].seen = true; badge_apply(); }
bool ui_notice_take_seen(uint32_t* id) {
  UiLock lock;
  if (!seenN) return false;
  *id = seenQ[0]; memmove(seenQ, seenQ + 1, sizeof(uint32_t) * --seenN);
  return true;
}
// A tap on the open card: it has been read; show the next older one, or close after the oldest.
bool ui_notice_tap() {
  if (!visible(nCard)) return false;
  mark_seen(viewing);
  view(viewing - 1, 15000);
  return true;
}
static void on_badge(lv_event_t*) {       // a tap on the badge: the newest unseen notification, else the newest one
  int i = nCount - 1;
  for (int k = nCount - 1; k >= 0; k--) if (!notes[k].seen) { i = k; break; }
  view(i, 15000);
}

// ---------------- meeting mark ----------------
static lv_obj_t *rec, *recLbl, *recHint;
static bool recOn = false; static uint32_t recT0 = 0, recShown = 0xFFFFFFFF;
static volatile bool recStop = false;
static void on_rec(lv_event_t*) { if (recOn) recStop = true; }
static void rec_text() {
  uint32_t s = (millis() - recT0) / 1000;
  if (s == recShown) return;
  recShown = s;
  if (s >= 3600) lv_label_set_text_fmt(recLbl, TXT_REC " %u:%02u:%02u", (unsigned)(s / 3600), (unsigned)(s / 60 % 60), (unsigned)(s % 60));
  else lv_label_set_text_fmt(recLbl, TXT_REC " %02u:%02u", (unsigned)(s / 60), (unsigned)(s % 60));
}
void ui_meeting(bool on, uint32_t secs) {
  UiLock lock;
  recOn = on; recStop = false;
  if (on) { recT0 = millis() - secs * 1000; recShown = 0xFFFFFFFF; rec_text(); }
  show(rec, on);
}
bool ui_idle() { return state == UI_IDLE; }
bool ui_meeting_stop_tapped() { bool s = recStop; recStop = false; return s; }

// ---------------- setup, state, loop ----------------
void ui_agent_init(lv_obj_t* scr) {
  lblStatus = lv_label_create(scr);
  lv_obj_set_style_text_font(lblStatus, ui_font(FONT_SMALL), 0);
  lv_obj_set_style_text_color(lblStatus, lv_color_hex(0xC8C8C8), 0);
  lv_obj_set_style_text_align(lblStatus, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_width(lblStatus, ui_px(240));
  lv_label_set_long_mode(lblStatus, LV_LABEL_LONG_MODE_DOTS);
  lv_obj_align(lblStatus, LV_ALIGN_BOTTOM_MID, 0, ui_px(-84));
  lv_label_set_text(lblStatus, "");
  lv_obj_add_flag(lblStatus, LV_OBJ_FLAG_HIDDEN);

  nCard = make_card(scr, &nTitle, &nBody, &nFoot);
  apCard = make_card(scr, &apTitle, &apText, &apFoot);
  apFace = ui_mini_face(apCard);                     // the card keeps a small asking face at the top
  lv_obj_align(apTitle, LV_ALIGN_CENTER, 0, ui_px(-56)); // the title centred at 124, the request from 150
  lv_obj_align(apText, LV_ALIGN_TOP_MID, 0, ui_px(150));
  apAllow = make_button(apCard, TXT_ALLOW, true, +1, ui_px(-62));
  apDeny  = make_button(apCard, TXT_DENY, false, -1, ui_px(62));

  badge = lv_obj_create(scr);                        // unseen notifications: a filled circle with the count
  lv_obj_set_size(badge, ui_px(34), ui_px(34));
  lv_obj_align(badge, LV_ALIGN_TOP_MID, 0, ui_px(SCREEN_ROUND ? 30 : 16));
  lv_obj_set_style_radius(badge, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(badge, ui_accent(), 0);
  lv_obj_set_style_border_width(badge, 0, 0);
  lv_obj_set_style_pad_all(badge, 0, 0);
  lv_obj_set_ext_click_area(badge, ui_px(14));          // easier to hit than it looks
  lv_obj_clear_flag(badge, LV_OBJ_FLAG_SCROLLABLE);
  badgeNum = lv_label_create(badge);
  lv_obj_set_style_text_font(badgeNum, ui_font(FONT_SMALL), 0);
  lv_obj_set_style_text_color(badgeNum, lv_color_black(), 0);
  lv_obj_center(badgeNum);
  lv_obj_add_event_cb(badge, on_badge, LV_EVENT_CLICKED, NULL);
  lv_obj_add_flag(badge, LV_OBJ_FLAG_HIDDEN);

  // Meeting mark on the top layer: above every card, face and the camera mark.
  rec = lv_obj_create(lv_layer_top());
  lv_obj_set_size(rec, ui_px(SCREEN_ROUND ? 136 : 150), ui_px(36));
  lv_obj_align(rec, LV_ALIGN_TOP_MID, 0, ui_px(SCREEN_ROUND ? 22 : 12));
  lv_obj_set_style_radius(rec, ui_px(18), 0);
  lv_obj_set_style_bg_color(rec, lv_color_black(), 0);
  lv_obj_set_style_bg_opa(rec, LV_OPA_80, 0);
  lv_obj_set_style_border_color(rec, RED, 0);
  lv_obj_set_style_border_width(rec, ui_px(2), 0);
  lv_obj_set_style_pad_all(rec, 0, 0);
  lv_obj_clear_flag(rec, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_t* dot = lv_obj_create(rec);
  lv_obj_set_size(dot, ui_px(14), ui_px(14));
  lv_obj_align(dot, LV_ALIGN_LEFT_MID, ui_px(12), 0);
  lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(dot, RED, 0);
  lv_obj_set_style_border_width(dot, 0, 0);
  lv_obj_clear_flag(dot, (lv_obj_flag_t)(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE));
  recLbl = lv_label_create(rec);
  lv_obj_set_style_text_font(recLbl, ui_font(FONT_SMALL), 0);
  lv_obj_set_style_text_color(recLbl, lv_color_white(), 0);
  lv_obj_align(recLbl, LV_ALIGN_LEFT_MID, ui_px(32), 0);
  recHint = lv_label_create(lv_layer_top());          // under the mark: how to stop it
  lv_obj_set_style_text_font(recHint, ui_font(FONT_SMALL), 0);
  lv_obj_set_style_text_color(recHint, GREY, 0);
  lv_label_set_text(recHint, TXT_REC_STOP);
  lv_obj_align_to(recHint, rec, LV_ALIGN_OUT_BOTTOM_MID, 0, ui_px(4));
  lv_obj_set_parent(recHint, rec);                   // hidden and shown with the mark
  lv_obj_add_flag(rec, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
  lv_obj_add_event_cb(rec, on_rec, LV_EVENT_CLICKED, NULL);   // the only tap that does anything during a meeting
  lv_obj_set_ext_click_area(rec, ui_px(10));
  lv_obj_add_flag(rec, LV_OBJ_FLAG_HIDDEN);
}

// Called from ui_set_state (lock held).
void ui_agent_state(UiState s) {
  state = s;
  if (s == UI_IDLE || s == UI_PORTAL) { lv_label_set_text(lblStatus, ""); apId = 0; show(apCard, false); }   // the turn is over
  if (s != UI_IDLE && visible(nCard)) { viewing = -1; show(nCard, false); }                                    // talking needs the face
  lv_obj_set_style_bg_color(badge, ui_accent(), 0);
  for (lv_obj_t* o : {nTitle, apTitle}) lv_obj_set_style_text_color(o, ui_accent(), 0);
  lv_obj_set_style_bg_color(apAllow, ui_face_color(), 0);
  lv_obj_invalidate(apFace);                          // the face colour may have changed
  status_apply(); badge_apply();
}

// Called from ui_loop (lock held): the approval countdown, the notification card's timeout, the meeting clock.
void ui_agent_loop() {
  uint32_t now = millis();
  if (apId && visible(apCard)) {
    int left = ui_after(now, apUntil) ? 0 : (int)((apUntil - now + 999) / 1000);
    if (left != apLeft) {
      apLeft = left;
      if (*apHint) lv_label_set_text_fmt(apFoot, "%s  %d s", apHint, left); else lv_label_set_text_fmt(apFoot, "%d s", left);
    }
  }
  if (viewing >= 0 && ui_after(now, noteUntil)) { viewing = -1; show(nCard, false); badge_apply(); }
  if (recOn) rec_text();
}
