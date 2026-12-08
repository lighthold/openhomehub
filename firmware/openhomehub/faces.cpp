// The swipe screens next to the Crescent face. Everything is drawn with LVGL's own draw calls (arcs, lines, labels)
// into one full-screen RGB565 canvas in PSRAM, in the Crescent's palette: warm black ground, amber marks, a coral
// accent for seconds and warnings. Geometry is written for a 360-unit screen and scaled by UI_SCALE, so the same code
// fits the 800 px orb, the 720 px cube and the 360 and 240 px minis.
// A screen is redrawn only when its content key changes (the second, the timer's whole second, the talk minutes, the
// flash phase), so an idle face costs nothing between changes.
#include "faces.h"
#include "config.h"
#include "i18n.h"
#include "lvgl_port.h"
#include <Arduino.h>
#include <math.h>
#include <time.h>
#include <esp_heap_caps.h>

namespace {

constexpr int kSide = SCREEN_W;
constexpr float kUnit = UI_SCALE;                    // panel pixels per design unit (360 units across)

const lv_color_t kGround = lv_color_hex(0x100E0C);
const lv_color_t kAmber  = lv_color_hex(0xFFC56B);
const lv_color_t kCoral  = lv_color_hex(0xFF6A3D);
const lv_color_t kDim    = lv_color_hex(0x5C4730);   // amber at about a third, for quiet marks
const lv_color_t kFaint  = lv_color_hex(0x2B231A);   // tracks behind gauges

lv_obj_t* canvasObj = nullptr;
uint16_t* pixels = nullptr;
int current = FACE_EYES;
uint32_t drawnKey = UINT32_MAX;                      // content key of what the canvas holds now

struct Ring { bool ringing = false, isTimer = false; } ring;
struct Talk { float left = -1, limit = 30; } talk;
struct Countdown { bool on = false; uint32_t endMs = 0, totalMs = 0; } countdown;

int u(float v) { return (int)lroundf(v * kUnit); }  // design units -> panel pixels
int mid() { return kSide / 2; }

// --- drawing on one layer -------------------------------------------------------------------------------------------
class Painter {
 public:
  Painter() { lv_canvas_init_layer(canvasObj, &layer_); }
  ~Painter() { lv_canvas_finish_layer(canvasObj, &layer_); }

  // A ring segment; angles in degrees clockwise from 12 o'clock (LVGL counts from 3 o'clock).
  void arc(float radius, float width, float fromDeg, float toDeg, lv_color_t color, bool roundEnds = true) {
    if (toDeg - fromDeg < 0.5f) return;
    lv_draw_arc_dsc_t d;
    lv_draw_arc_dsc_init(&d);
    d.center.x = mid();
    d.center.y = mid();
    d.radius = (uint16_t)u(radius + width / 2);       // LVGL measures to the outer edge
    d.width = u(width);
    // LVGL wants 0..359 (the end may be start + 360 for a full ring) and draws clockwise from start to end.
    int32_t start = ((int32_t)lroundf(fromDeg - 90) % 360 + 360) % 360, span = (int32_t)lroundf(toDeg - fromDeg);
    d.start_angle = start;
    d.end_angle = span >= 360 ? start + 360 : (start + span) % 360;
    d.rounded = roundEnds;
    d.color = color;
    lv_draw_arc(&layer_, &d);
  }

  // A stroke along the ray at `deg` (clockwise from 12) from radius r0 to r1; r0 < 0 starts behind the centre.
  void ray(float deg, float r0, float r1, float width, lv_color_t color) {
    float a = deg * (float)M_PI / 180.0f, sx = sinf(a), cy = -cosf(a);
    lv_draw_line_dsc_t d;
    lv_draw_line_dsc_init(&d);
    d.p1.x = mid() + lroundf(sx * r0 * kUnit);
    d.p1.y = mid() + lroundf(cy * r0 * kUnit);
    d.p2.x = mid() + lroundf(sx * r1 * kUnit);
    d.p2.y = mid() + lroundf(cy * r1 * kUnit);
    d.width = u(width) < 1 ? 1 : u(width);
    d.round_start = d.round_end = 1;
    d.color = color;
    lv_draw_line(&layer_, &d);
  }

  // A filled disc at polar position (deg, r) from the centre.
  void dot(float deg, float r, float radius, lv_color_t color) {
    float a = deg * (float)M_PI / 180.0f;
    int x = mid() + lroundf(sinf(a) * r * kUnit), y = mid() - lroundf(cosf(a) * r * kUnit), k = u(radius) < 1 ? 1 : u(radius);
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.bg_color = color;
    d.radius = LV_RADIUS_CIRCLE;
    lv_area_t box = {x - k, y - k, x + k, y + k};
    lv_draw_rect(&layer_, &d, &box);
  }

  // One line of text centred horizontally, its middle at `y` design units below the centre (negative: above).
  void text(const char* s, UiFont f, float y, lv_color_t color) {
    const lv_font_t* font = ui_font(f);
    int h = lv_font_get_line_height(font), cyPx = mid() + u(y);
    lv_draw_label_dsc_t d;
    lv_draw_label_dsc_init(&d);
    d.text = s;
    d.text_local = 1;                                 // the caller's buffer is gone by the time the layer renders
    d.font = font;
    d.color = color;
    d.align = LV_TEXT_ALIGN_CENTER;
    lv_area_t box = {0, cyPx - h / 2, kSide - 1, cyPx + h - h / 2};
    lv_draw_label(&layer_, &d, &box);
  }

 private:
  lv_layer_t layer_;
};

// --- text helpers ---------------------------------------------------------------------------------------------------
void format_date(const tm& t, char* out, size_t n) {
  const char *day = TXT_WDAY[t.tm_wday % 7], *month = TXT_MONTH[t.tm_mon % 12];
  if (TXT_DATE_DAY_FIRST) snprintf(out, n, "%s %d. %s", day, t.tm_mday, month);
  else snprintf(out, n, "%s %s %d", day, month, t.tm_mday);
}

void format_clock(const tm& t, char* out, size_t n) {
  int h = CLOCK_24H ? t.tm_hour : (t.tm_hour % 12 ? t.tm_hour % 12 : 12);
  snprintf(out, n, CLOCK_24H ? "%02d:%02d" : "%d:%02d", h, t.tm_min);
}

void format_span(uint32_t secs, char* out, size_t n) {   // 9:05, 12:30 or 1:02:03
  if (secs >= 3600) snprintf(out, n, "%lu:%02lu:%02lu", (unsigned long)(secs / 3600), (unsigned long)(secs / 60 % 60), (unsigned long)(secs % 60));
  else snprintf(out, n, "%lu:%02lu", (unsigned long)(secs / 60), (unsigned long)(secs % 60));
}

uint32_t countdown_secs_left() {
  int32_t ms = faces_timer_left_ms();
  return ms > 0 ? (uint32_t)(ms + 999) / 1000 : 0;
}

bool flash_on() { return millis() % 1000 < 600; }

// --- the screens ----------------------------------------------------------------------------------------------------
constexpr float kRim = 168;                           // outer ring radius in design units

void paint_analog(const tm& t) {
  Painter p;
  for (int m = 0; m < 60; m++) {
    bool hour = m % 5 == 0;
    p.ray(m * 6.0f, hour ? kRim - 20 : kRim - 8, kRim, hour ? 5 : 2, hour ? kAmber : kDim);
  }
  char date[24];
  format_date(t, date, sizeof date);
  p.text(date, FONT_SMALL, 72, kDim);
  float sec = t.tm_sec, min = t.tm_min + sec / 60, hr = (t.tm_hour % 12) + min / 60;
  p.ray(hr * 30, -12, 86, 11, kAmber);
  p.ray(min * 6, -16, 136, 7, kAmber);
  p.ray(sec * 6, -26, 150, 2.5f, kCoral);
  p.dot(0, 0, 8, kAmber);
  p.dot(0, 0, 3.5f, kCoral);
}

// The countdown and talk gauges share one 300 degree track, open at the bottom.
constexpr float kTrackFrom = -150, kTrackSpan = 300, kTrackR = 150, kTrackW = 16;

void paint_timer() {
  Painter p;
  p.arc(kTrackR, kTrackW, kTrackFrom, kTrackFrom + kTrackSpan, kFaint);
  char big[16];
  if (countdown.on) {
    uint32_t left = countdown_secs_left();
    float share = countdown.totalMs ? fminf(1.0f, left * 1000.0f / countdown.totalMs) : 0;
    p.arc(kTrackR, kTrackW, kTrackFrom, kTrackFrom + kTrackSpan * share, left <= 10 ? kCoral : kAmber);
    format_span(left, big, sizeof big);
    p.text(big, FONT_CLOCK, 0, kAmber);
  } else {
    p.text("0:00", FONT_CLOCK, 0, kDim);
  }
  p.text(TXT_FACE_TIMER, FONT_SMALL, 78, kDim);
}

void paint_talk() {
  Painter p;
  p.arc(kTrackR, kTrackW, kTrackFrom, kTrackFrom + kTrackSpan, kFaint);
  int steps = (int)talk.limit / 5;                    // a notch every five minutes
  for (int i = 0; i <= steps && steps > 0; i++)
    p.ray(kTrackFrom + kTrackSpan * i / steps, kTrackR - kTrackW / 2 - 14, kTrackR - kTrackW / 2 - 4, 3, kDim);
  if (talk.left >= 0) {
    bool low = talk.left <= 5;
    p.arc(kTrackR, kTrackW, kTrackFrom, kTrackFrom + kTrackSpan * fminf(1.0f, talk.left / talk.limit), low ? kCoral : kAmber);
    char big[8];
    snprintf(big, sizeof big, "%d", (int)floorf(talk.left));
    p.text(big, FONT_CLOCK, -6, low ? kCoral : kAmber);
  }
  p.text(TXT_FACE_TALK, FONT_SMALL, 78, kDim);
}

void paint_digital(const tm& t) {
  Painter p;
  for (int s = 0; s < 60; s++) p.dot(s * 6.0f, kRim - 6, s % 5 ? 2.5f : 4, s <= t.tm_sec ? (s % 5 ? kAmber : kCoral) : kFaint);
  char clock[8], date[24];
  format_clock(t, clock, sizeof clock);
  format_date(t, date, sizeof date);
  p.text(clock, FONT_CLOCK, -8, kAmber);
  p.text(date, FONT_SMALL, 70, kDim);
}

void paint_alert(const tm* t) {
  Painter p;
  char clock[8] = "";
  if (t) format_clock(*t, clock, sizeof clock);
  if (!ring.ringing) {
    p.arc(kRim - 8, 4, 0, 360, kFaint, false);
    if (*clock) p.text(clock, FONT_CLOCK, -8, kDim);
    return;
  }
  bool lit = flash_on();
  p.arc(kRim - 12, 22, 0, 360, lit ? kCoral : kFaint, false);
  p.arc(kRim - 36, 4, 0, 360, lit ? kAmber : kDim, false);
  p.text(ring.isTimer ? TXT_RING_TIMER : TXT_RING_ALARM, FONT_MEDIUM, -78, lit ? kAmber : kDim);
  if (*clock) p.text(clock, FONT_CLOCK, 0, kAmber);
  p.text(TXT_RING_STOP, FONT_SMALL, 76, kDim);
}

// What each screen shows, reduced to a number: the canvas is repainted only when it changes.
uint32_t content_key(const tm* t) {
  uint32_t clock = t ? (uint32_t)(t->tm_yday * 86400 + t->tm_hour * 3600 + t->tm_min * 60 + t->tm_sec) : 0;
  switch (current) {
    case FACE_TIMER: return countdown.on ? countdown_secs_left() : 0x80000000u;
    case FACE_TALK:  return (uint32_t)lroundf((talk.left + 1) * 10) | (uint32_t)talk.limit << 20;
    case FACE_ALERT: return ring.ringing ? (flash_on() | ring.isTimer << 1 | (clock / 60) << 2) : 0x40000000u | clock / 60;
    default:         return clock;
  }
}

}  // namespace

void faces_init(lv_obj_t* parent) {
  pixels = (uint16_t*)heap_caps_aligned_alloc(64, (size_t)kSide * kSide * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!pixels) {
    Serial.println("[faces] canvas does not fit in PSRAM; swipe screens off");
    return;
  }
  canvasObj = lv_canvas_create(parent);
  lv_canvas_set_buffer(canvasObj, pixels, kSide, kSide, LV_COLOR_FORMAT_RGB565);
  lv_canvas_fill_bg(canvasObj, kGround, LV_OPA_COVER);
  lv_obj_set_pos(canvasObj, 0, 0);
  lv_obj_remove_flag(canvasObj, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
  // Taps and swipes go to the screen below, which owns the gestures.
  lv_obj_add_flag(canvasObj, (lv_obj_flag_t)(LV_OBJ_FLAG_HIDDEN | LV_OBJ_FLAG_EVENT_BUBBLE | LV_OBJ_FLAG_GESTURE_BUBBLE));
}

void faces_show(int id) {
  if (!canvasObj || id == current) return;
  current = id;
  drawnKey = UINT32_MAX;
  if (id == FACE_EYES) {
    lv_obj_add_flag(canvasObj, LV_OBJ_FLAG_HIDDEN);
    return;
  }
  faces_tick();                                       // paint before it becomes visible
  lv_obj_remove_flag(canvasObj, LV_OBJ_FLAG_HIDDEN);
}

void faces_tick() {
  if (!canvasObj || current == FACE_EYES) return;
  tm now;
  bool known = getLocalTime(&now, 0);
  tm noon = {};                                       // before NTP: hands parked at 12:00
  noon.tm_hour = 12;
  noon.tm_mday = 1;
  const tm* t = known ? &now : nullptr;
  uint32_t key = content_key(t);
  if (key == drawnKey) return;
  drawnKey = key;

  lv_canvas_fill_bg(canvasObj, kGround, LV_OPA_COVER);
  switch (current) {
    case FACE_ANALOG:  paint_analog(known ? now : noon); break;
    case FACE_TIMER:   paint_timer(); break;
    case FACE_TALK:    paint_talk(); break;
    case FACE_DIGITAL: paint_digital(known ? now : noon); break;
    case FACE_ALERT:   paint_alert(t); break;
  }
  lv_obj_invalidate(canvasObj);
}

void faces_set_caution(bool ringing, bool timer) {
  ring.ringing = ringing;
  if (ringing) ring.isTimer = timer;
  drawnKey = UINT32_MAX;
}

void faces_set_talk_left(float minutes, float limit) {
  talk.left = minutes;
  talk.limit = limit > 0 ? limit : 30;
  drawnKey = UINT32_MAX;
}

void faces_timer_set(uint32_t secs) {
  countdown.on = secs > 0;
  countdown.totalMs = secs * 1000UL;
  countdown.endMs = millis() + countdown.totalMs;
  drawnKey = UINT32_MAX;
}

void faces_timer_cancel() {
  countdown.on = false;
  drawnKey = UINT32_MAX;
}

bool faces_timer_running() { return countdown.on; }

int32_t faces_timer_left_ms() { return countdown.on ? (int32_t)(countdown.endMs - millis()) : 0; }

void faces_dump() {
  if (!pixels) return;
  Serial.printf("SHOT %d %d\n", kSide, kSide);
  Serial.flush();
  const uint8_t* bytes = (const uint8_t*)pixels;
  const size_t total = (size_t)kSide * kSide * 2;
  for (size_t at = 0; at < total;) {
    size_t n = total - at < 4096 ? total - at : 4096;
    Serial.write(bytes + at, n);
    Serial.flush();
    at += n;
  }
  Serial.println("\nSHOT END");
}
