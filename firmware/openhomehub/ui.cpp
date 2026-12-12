// The screen: the Crescent face, its idle life (blinks, glances), the clock card, the setup hotspot text, the Matter
// pairing card and the camera mark. The agent's cards live in ui_agent.cpp, the swipe screens in faces.cpp,
// and the relay's extra screens after them in ui_screens.cpp.
//
// The Crescent (docs/design/faces/README.md) is one round-capped stroke style in the face colour on warm black. Idle:
// two smiling arcs. Listening: they open into rings with pupils, thicker as the microphone gets louder. Thinking: two
// short arcs spinning together. Speaking: a cup-shaped mouth whose sweep follows the reply's loudness. Every state only
// sets targets for radius, sweep, stroke and rotation; a 30 ms LVGL timer eases towards them, so changes are morphs.
// tools/render_face_designs.py draws the same model for the docs.
//
// Layout is in 360-unit design space (centre 180,180) and scaled to the panel. Each eye is a fixed square whose
// arc is drawn in LV_EVENT_DRAW_MAIN and clipped to the box. A blink flattens the arc by growing its radius (to about
// 230 units) while keeping the chord; an lv_arc widget would grow, and invalidate, with it. Each frame invalidates
// only the eye boxes and, while speaking, the mouth box.
#include "ui.h"
#include "ui_util.h"
#include "config.h"
#include "board.h"
#include "faces.h"
#include "i18n.h"
#include "ui_screens.h"
#include "net.h"
#include <Preferences.h>
#include <math.h>
#include <time.h>

volatile uint32_t g_ui_frames = 0;                    // face frames drawn, for the status line

namespace {

float deg2rad(float d) { return d * (float)M_PI / 180.f; }
float random_between(float lo, float hi) { return lo + (hi - lo) * (float)(esp_random() % 10000) / 10000.f; }
// Moves `value` a fraction `rate` of the way to `target`, snapping when close.
float approach(float value, float target, float rate) {
  float gap = target - value;
  return fabsf(gap) < 0.004f ? target : value + gap * rate;
}
void set_visible(lv_obj_t* o, bool on) { on ? lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN) : lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN); }
bool is_visible(lv_obj_t* o) { return o && !lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN); }
void make_inert(lv_obj_t* o) { lv_obj_remove_flag(o, (lv_obj_flag_t)(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE)); }
// Corner radius for things that follow the screen edge: a circle on round panels, a rounded square otherwise.
int32_t edge_radius() { return SCREEN_ROUND ? LV_RADIUS_CIRCLE : ui_px(18); }

UiState uiState = UI_IDLE;

// ==== the personal look ===============================================================================================
// From the relay (ui_set_look), kept in NVS "ui": "eye" (face colour), "accent" (labels, badge, Allow) and "name"
// (shown while speaking, upper case).
struct Look {
  uint32_t face = FACE_RGB_DEFAULT, accent = ACCENT_RGB_DEFAULT;
  char name[24] = "";
  void load() {
    Preferences nvs;
    nvs.begin("ui", true);
    face = nvs.getUInt("eye", FACE_RGB_DEFAULT);
    accent = nvs.getUInt("accent", ACCENT_RGB_DEFAULT);
    String n = nvs.getString("name", ASSISTANT_NAME);
    nvs.end();
    n.toUpperCase();
    strlcpy(name, n.c_str(), sizeof name);
  }
  void save() const {
    Preferences nvs;
    nvs.begin("ui", false);
    nvs.putUInt("eye", face);
    nvs.putUInt("accent", accent);
    nvs.putString("name", name);
    nvs.end();
  }
} look;

// ==== the face ========================================================================================================
// One stroke in panel pixels: centre, centre-line radius, start and end angle (degrees clockwise from 3 o'clock),
// width and opacity.
struct Stroke { float x, y, radius, from, to, width; uint8_t alpha; };

Stroke design_stroke(float x, float y, float radius, float from, float to, float width, float alpha) {
  float a = alpha < 0 ? 0 : alpha > 1 ? 1 : alpha;
  return { x * UI_SCALE, y * UI_SCALE, radius * UI_SCALE, from, to, width * UI_SCALE, (uint8_t)lroundf(255.f * a) };
}

void paint_stroke(lv_event_t* e) {
  const Stroke* s = (const Stroke*)lv_event_get_user_data(e);
  float span = s->to - s->from;
  if (!s->alpha || span < 0.5f) return;
  lv_draw_arc_dsc_t d;
  lv_draw_arc_dsc_init(&d);
  d.color = lv_color_hex(look.face);
  d.opa = s->alpha;
  d.rounded = 1;
  d.width = max<int32_t>(1, lroundf(s->width));
  d.center.x = lroundf(s->x);
  d.center.y = lroundf(s->y);
  d.radius = (uint16_t)lroundf(s->radius + s->width / 2);   // LVGL wants the outer edge
  if (span >= 359.5f) {
    d.start_angle = 0;
    d.end_angle = 360;
  } else {
    int32_t a0 = ((int32_t)lroundf(s->from) % 360 + 360) % 360, a1 = ((int32_t)lroundf(s->to) % 360 + 360) % 360;
    if (a0 == a1) return;
    d.start_angle = a0;
    d.end_angle = a1;
  }
  lv_draw_arc(lv_event_get_layer(e), &d);
}

// Blinks while idle (and on the setup screen): close in 90 ms, stay shut 40 ms, open in 130 ms, every 2.5 to 6 s,
// and one blink in five is a double blink. Listening, thinking and speaking never blink.
class Blinker {
 public:
  void start_in(uint32_t now, uint32_t ms) { next_ = now + ms; }
  void stop() { running_ = false; openness_ = 1; }
  float openness() const { return openness_; }          // 1 open .. 0.12 shut
  void update(uint32_t now, bool allowed) {
    if (!running_ && allowed && ui_after(now, next_)) {
      running_ = true;
      began_ = now;
      twice_ = esp_random() % 5 == 0;
    }
    if (!running_) return;
    uint32_t t = now - began_;
    if (t < 90) openness_ = 1 - 0.88f * t / 90.f;
    else if (t < 130) openness_ = 0.12f;
    else if (t < 260) openness_ = 0.12f + 0.88f * (t - 130) / 130.f;
    else finish(now);
  }

 private:
  void finish(uint32_t now) {
    running_ = false;
    openness_ = 1;
    next_ = twice_ ? now + 120 : now + (uint32_t)random_between(2500, 6000);
    twice_ = false;
  }
  bool running_ = false, twice_ = false;
  uint32_t began_ = 0, next_ = 0;
  float openness_ = 1;
};

// Where the eyes look, in design units. Idle eyes drift to a new spot every 1.2 to 4 s (back to the middle one time
// in three, otherwise up to 20 sideways and 12 up or down) and look up at an unseen-notification badge. Busy eyes
// look straight ahead.
class Gaze {
 public:
  float x = 0, y = 0;
  void update(uint32_t now, bool wander, bool badge) {
    if (badge) aim(0, -9);
    else if (!wander) aim(0, 0);
    else if (ui_after(now, next_)) {
      if (esp_random() % 3 == 0) aim(0, 0);
      else aim(random_between(-20, 20), random_between(-12, 12));
      next_ = now + (uint32_t)random_between(1200, 4000);
    }
    x = approach(x, tx_, 0.22f);
    y = approach(y, ty_, 0.22f);
  }

 private:
  void aim(float ax, float ay) { tx_ = ax; ty_ = ay; }
  float tx_ = 0, ty_ = 0;
  uint32_t next_ = 0;
};

struct Face {
  // The widest frame is partway from a smile to a ring, when the sweep grows faster than the radius shrinks.
  static constexpr int eyeBox = SCREEN_W <= 360 ? 123 : 110;
  lv_obj_t* eye[2] = {};
  lv_obj_t* pupil[2] = {};
  lv_obj_t* mouth = nullptr;
  Stroke eyeStroke[2] = {}, mouthStroke = {};
  // eased state, 0..1
  float listening = 0, thinking = 0, speaking = 0;
  float speech = 0, speechTarget = 0, mic = 0, micTarget = 0;
  float spinDeg = 0;
  Blinker blink;
  Gaze gaze;
  uint32_t lastStep = 0;
  bool onScreen = true;                                  // false while a swipe screen or the alarm covers it
  float drawn[9] = {-1};                                 // inputs of the last frame: skip identical frames

  void forget_last_frame() { drawn[0] = -1; }

  void place_box(lv_obj_t* o, float cx, float cy, float w, float h) {
    lv_obj_set_pos(o, lroundf((cx - w / 2) * UI_SCALE), lroundf((cy - h / 2) * UI_SCALE));
  }

  void render() {
    const float open = blink.openness(), gx = gaze.x, gy = gaze.y;
    const bool spinning = thinking > 0.02f;
    float inputs[9] = {listening, thinking, speaking, open, gx, gy, mic * listening, speech * speaking, spinning ? spinDeg : 0};
    if (!memcmp(inputs, drawn, sizeof inputs)) return;
    memcpy(drawn, inputs, sizeof inputs);

    float idle = SCREEN_W <= 360 ? fmaxf(0, 1 - listening - thinking - speaking) : 0;
    float radius = 44 + 6.6f * idle - 13 * fmaxf(listening, thinking);
    float sweep = fminf(360, 100 + 260 * listening + 50 * thinking);
    float width = 16 + 2.4f * idle + 4 * listening * mic;
    if (open < 0.999f && !spinning) {                    // blink: same chord, flatter arc
      float chord = 2 * radius * sinf(deg2rad(fminf(sweep, 180) / 2));
      radius += (1 - open) * 190;
      sweep = 2 * asinf(fminf(1.f, chord / (2 * radius))) * 180.f / (float)M_PI;
    }
    // A smile's arc hangs below its centre; this offset keeps the middle of its height on the eye's centre.
    float sag = radius * (1 + cosf(deg2rad(sweep / 2))) / 2;
    float pupilAlpha = listening > 0.5f && open > 0.6f ? (listening - 0.5f) * 2 : 0;
    for (int side = 0; side < 2; side++) {
      float ex = 180 + (side ? 62 : -62) + gx, ey = 162 + gy;
      place_box(eye[side], ex, ey, eyeBox, eyeBox);
      if (sweep >= 359.5f) {
        eyeStroke[side] = design_stroke(ex, ey, radius, 0, 360, width, 1);
      } else if (spinning) {
        // The smile's vertical offset would clip a downward-facing spinner. Centre it by the first quarter turn.
        float turn = thinking * spinDeg, mid = 270 + turn;
        float offset = sag * (1 - thinking) * fmaxf(0, 1 - turn / 90);
        eyeStroke[side] = design_stroke(ex, ey + offset, radius, mid - sweep / 2, mid + sweep / 2, width, 1);
      } else {
        eyeStroke[side] = design_stroke(ex, ey + sag, radius, 270 - sweep / 2, 270 + sweep / 2, width, 1);
      }
      lv_obj_invalidate(eye[side]);
      bool showPupil = pupilAlpha > 0.01f && onScreen;
      if (showPupil) {
        lv_obj_set_pos(pupil[side], lroundf((ex + gx * 0.15f - 9) * UI_SCALE), lroundf((ey + 2 - 9) * UI_SCALE));
        lv_obj_set_style_bg_opa(pupil[side], (lv_opa_t)lroundf(pupilAlpha * 255), 0);
      }
      set_visible(pupil[side], showPupil);
    }
    bool showMouth = speaking > 0.01f && onScreen;
    if (showMouth) {
      float mx = 180 + gx * 0.6f, my = 206 + gy * 0.6f, half = 35 + 45 * speech;
      place_box(mouth, mx, my, 72, 72);
      mouthStroke = design_stroke(mx, my, 27, 90 - half, 90 + half, 15, speaking);
      lv_obj_invalidate(mouth);
    }
    set_visible(mouth, showMouth);
    g_ui_frames++;
  }

  // Every 30 ms in the LVGL task.
  void step(uint32_t now) {
    uint32_t dt = lastStep ? now - lastStep : 30;
    lastStep = now;
    bool restful = uiState == UI_IDLE || uiState == UI_PORTAL;
    blink.update(now, restful);
    gaze.update(now, restful, uiState == UI_IDLE && ui_agent_badge_shown());
    listening = approach(listening, uiState == UI_LISTENING, 0.25f);
    thinking = approach(thinking, uiState == UI_THINKING, 0.25f);
    speaking = approach(speaking, uiState == UI_SPEAKING, 0.25f);
    speech = approach(speech, uiState == UI_SPEAKING ? speechTarget : 0.f, 0.5f);
    mic = approach(mic, uiState == UI_LISTENING ? micTarget : 0.f, 0.4f);
    spinDeg = thinking > 0.02f ? fmodf(spinDeg + 0.33f * dt, 360.f) : 0;   // 330 degrees a second
    if (onScreen) render();
  }

  void build(lv_obj_t* parent) {
    for (int side = 0; side < 2; side++) {
      eye[side] = lv_obj_create(parent);
      lv_obj_remove_style_all(eye[side]);
      lv_obj_set_size(eye[side], ui_px(eyeBox), ui_px(eyeBox));
      lv_obj_add_event_cb(eye[side], paint_stroke, LV_EVENT_DRAW_MAIN, &eyeStroke[side]);
      pupil[side] = lv_obj_create(parent);
      lv_obj_remove_style_all(pupil[side]);
      lv_obj_set_size(pupil[side], ui_px(18), ui_px(18));
      lv_obj_set_style_radius(pupil[side], LV_RADIUS_CIRCLE, 0);
      lv_obj_set_style_bg_color(pupil[side], lv_color_hex(look.face), 0);
      set_visible(pupil[side], false);
    }
    mouth = lv_obj_create(parent);
    lv_obj_remove_style_all(mouth);
    lv_obj_set_size(mouth, ui_px(72), ui_px(72));
    lv_obj_add_event_cb(mouth, paint_stroke, LV_EVENT_DRAW_MAIN, &mouthStroke);
    set_visible(mouth, false);
    for (lv_obj_t* o : {eye[0], eye[1], pupil[0], pupil[1], mouth}) make_inert(o);
    render();
  }

  void show(bool on) {
    onScreen = on;
    if (on) {
      set_visible(eye[0], true);
      set_visible(eye[1], true);
      forget_last_frame();
    } else {
      for (lv_obj_t* o : {eye[0], eye[1], pupil[0], pupil[1], mouth}) set_visible(o, false);
    }
  }
} face;

void face_timer(lv_timer_t*) { face.step(millis()); }

// The approval card's small asking face: the listening rings with pupils at half size. Drawn once when it appears.
void paint_mini_face(lv_event_t* e) {
  lv_area_t box;
  lv_obj_get_coords(lv_event_get_target_obj(e), &box);
  const int32_t cx = (box.x1 + box.x2) / 2, cy = (box.y1 + box.y2) / 2;
  lv_draw_arc_dsc_t d;
  lv_draw_arc_dsc_init(&d);
  d.color = lv_color_hex(look.face);
  d.start_angle = 0;
  d.end_angle = 360;
  for (int side = -1; side <= 1; side += 2) {
    int32_t x = cx + side * ui_px(31);
    d.center.x = x;
    d.center.y = cy;
    d.width = max<int32_t>(1, ui_px(8));
    d.radius = (uint16_t)ui_px(19.5f);
    lv_draw_arc(lv_event_get_layer(e), &d);
    d.center.y = cy + ui_px(1);                          // the pupil: a ring as thick as its radius
    d.radius = (uint16_t)max<int32_t>(1, ui_px(4.5f));
    d.width = d.radius;
    lv_draw_arc(lv_event_get_layer(e), &d);
  }
}

// ==== the other layers ================================================================================================
lv_obj_t* screen = nullptr;
lv_obj_t* banner = nullptr;                              // one line under the face: LISTENING, the speaker's name, UPDATING
lv_obj_t* setupText = nullptr;                           // the hotspot's name and password

struct ClockCard {                                       // full-screen clock, date and weather, shown for a while
  lv_obj_t *root = nullptr, *time = nullptr, *date = nullptr, *weather = nullptr;
  uint32_t hideAt = 0;
  void hide() {
    set_visible(root, false);
    hideAt = 0;
  }
  void refresh(const tm& t) {
    char text[24];
    int hour = CLOCK_24H ? t.tm_hour : (t.tm_hour % 12 ? t.tm_hour % 12 : 12);
    snprintf(text, sizeof text, CLOCK_24H ? "%02d:%02d" : "%d:%02d", hour, t.tm_min);
    lv_label_set_text(time, text);
    const char *day = TXT_WDAY[t.tm_wday % 7], *month = TXT_MONTH[t.tm_mon % 12];   // newlib names are English only
    if (TXT_DATE_DAY_FIRST) snprintf(text, sizeof text, "%s %d. %s", day, t.tm_mday, month);
    else snprintf(text, sizeof text, "%s %s %d", day, month, t.tm_mday);
    lv_label_set_text(date, text);
  }
} clockCard;

struct PairingCard {                                     // Matter: the QR code on a white square, the manual code below
  lv_obj_t *root = nullptr, *title = nullptr, *qr = nullptr, *code = nullptr;
  bool shown() const { return is_visible(root); }
} pairing;

lv_obj_t* cameraMark[3] = {};                            // edge ring, camera body, viewfinder bump

int chosenScreen = FACE_EYES;                            // the swipe position, kept in NVS "ui"/"face"
bool alarmRinging = false;

// The alarm screen while ringing; the face while a turn is on; otherwise the screen the owner swiped to.
// The relay's screens (ui_screens.cpp) come after the faces; when the one shown goes away, the swipe falls back to the
// last one left, or the face.
void show_current_view() {
  int pages = ui_screens_count();
  if (chosenScreen >= FACE_COUNT + pages) chosenScreen = pages ? FACE_COUNT + pages - 1 : FACE_EYES;
  int view = alarmRinging ? FACE_ALERT : uiState != UI_IDLE ? FACE_EYES : chosenScreen;
  face.show(view == FACE_EYES);
  faces_show(view < FACE_COUNT ? view : FACE_EYES);      // FACE_EYES hides the canvas
  ui_screens_show(view < FACE_COUNT ? -1 : view - FACE_COUNT);
}

// ==== touch ===========================================================================================================
// Taps, swipes and holds come from LVGL's input task. They only set the flags below; the main loop picks them up
// through ui_tapped(), ui_swipe() and ui_hold_event().
struct Touch {
  volatile bool tapped = false;
  volatile int swipe = 0;                                // +1 up (louder), -1 down (quieter)
  volatile int hold = HOLD_NONE;
  uint32_t downAt = 0;                                   // 0: no hold being timed
  bool swiped = false, onPairing = false, longSent = false, eatTap = false;
} touch;

void release_finger() { lv_indev_wait_release(lv_indev_active()); }

void on_click(lv_event_t*) {
  if (touch.eatTap) {                                    // the finger was held: not a tap
    touch.eatTap = false;
    return;
  }
  if (pairing.shown()) {                                 // a tap only closes the pairing card
    set_visible(pairing.root, false);
    return;
  }
  if (ui_notice_tap()) return;                           // pages through or closes a notification
  touch.tapped = true;
}

// Holds are timed from the finger going down; a swipe cancels them. 1-5 s and let go: HOLD_PRESS. Still down at 5 s:
// HOLD_LONG. 10 s on the pairing card: HOLD_RESET.
void on_press(lv_event_t*) {
  touch.downAt = millis();
  touch.swiped = touch.longSent = touch.eatTap = false;
  touch.onPairing = pairing.shown();
}

void on_still_pressed(lv_event_t*) {
  if (touch.swiped || !touch.downAt) return;
  uint32_t held = millis() - touch.downAt;
  if (!touch.longSent && held >= 5000) {
    touch.longSent = touch.eatTap = true;
    touch.hold = HOLD_LONG;
  }
  if (touch.onPairing && held >= 10000) {
    touch.hold = HOLD_RESET;
    touch.downAt = 0;
    release_finger();
  }
}

void on_release(lv_event_t*) {
  if (touch.swiped || !touch.downAt) return;
  uint32_t held = millis() - touch.downAt;
  touch.downAt = 0;
  if (held < 1000) return;
  touch.eatTap = true;
  if (held < 5000 && !touch.onPairing) touch.hold = HOLD_PRESS;
}

// Up and down change the volume (the side key is inside the case). Left and right step through the idle screens.
void on_swipe(lv_event_t*) {
  touch.swiped = true;
  lv_dir_t dir = lv_indev_get_gesture_dir(lv_indev_active());
  if (dir == LV_DIR_TOP || dir == LV_DIR_BOTTOM) {
    touch.swipe = dir == LV_DIR_TOP ? 1 : -1;
    release_finger();                                    // so the swipe is not also a tap
    return;
  }
  if ((dir != LV_DIR_LEFT && dir != LV_DIR_RIGHT) || uiState != UI_IDLE || alarmRinging) return;
  int views = FACE_COUNT + ui_screens_count();           // the relay's screens after the faces
  chosenScreen = (chosenScreen + (dir == LV_DIR_LEFT ? 1 : views - 1)) % views;
  if (chosenScreen < FACE_COUNT) {                       // a relay screen is gone after a restart: not kept
    Preferences nvs;
    nvs.begin("ui", false);
    nvs.putUChar("face", (uint8_t)chosenScreen);
    nvs.end();
  }
  clockCard.hide();
  show_current_view();
  release_finger();
}

// ==== building the screen =============================================================================================
lv_obj_t* add_label(lv_obj_t* parent, UiFont font, lv_color_t color) {
  lv_obj_t* l = lv_label_create(parent);
  lv_obj_set_style_text_font(l, ui_font(font), 0);
  lv_obj_set_style_text_color(l, color, 0);
  lv_label_set_text(l, "");
  return l;
}

lv_obj_t* add_fullscreen_panel(lv_obj_t* parent, lv_color_t bg) {
  lv_obj_t* p = lv_obj_create(parent);
  lv_obj_set_size(p, SCREEN_W, SCREEN_H);
  lv_obj_center(p);
  lv_obj_set_style_bg_color(p, bg, 0);
  lv_obj_set_style_border_width(p, 0, 0);
  lv_obj_set_style_radius(p, 0, 0);
  lv_obj_set_style_pad_all(p, 0, 0);
  return p;
}

void build_clock_card() {
  clockCard.root = add_fullscreen_panel(screen, lv_color_hex(UI_BG_RGB));
  clockCard.time = add_label(clockCard.root, FONT_CLOCK, lv_color_white());
  lv_obj_align(clockCard.time, LV_ALIGN_CENTER, 0, ui_px(-30));
  clockCard.date = add_label(clockCard.root, FONT_SMALL, lv_color_hex(look.accent));
  lv_obj_align(clockCard.date, LV_ALIGN_CENTER, 0, ui_px(25));
  clockCard.weather = add_label(clockCard.root, FONT_SMALL, lv_color_white());
  lv_obj_align(clockCard.weather, LV_ALIGN_CENTER, 0, ui_px(65));
  set_visible(clockCard.root, false);
}

// Nothing on the pairing card takes clicks, so taps and holds reach the screen handlers (a tap closes it).
void build_pairing_card() {
  pairing.root = add_fullscreen_panel(screen, lv_color_black());
  pairing.title = add_label(pairing.root, FONT_SMALL, lv_color_hex(look.accent));
  lv_label_set_text(pairing.title, TXT_MATTER_TITLE);
  lv_obj_align(pairing.title, LV_ALIGN_TOP_MID, 0, ui_px(44));
  lv_obj_t* quiet = lv_obj_create(pairing.root);       // the white quiet zone around the code
  lv_obj_set_size(quiet, ui_px(166), ui_px(166));
  lv_obj_align(quiet, LV_ALIGN_CENTER, 0, ui_px(-6));
  lv_obj_set_style_bg_color(quiet, lv_color_white(), 0);
  lv_obj_set_style_border_width(quiet, 0, 0);
  lv_obj_set_style_radius(quiet, ui_px(8), 0);
  lv_obj_set_style_pad_all(quiet, 0, 0);
  pairing.qr = lv_qrcode_create(quiet);
  lv_qrcode_set_size(pairing.qr, ui_px(146));
  lv_qrcode_set_dark_color(pairing.qr, lv_color_black());
  lv_qrcode_set_light_color(pairing.qr, lv_color_white());
  lv_obj_center(pairing.qr);
  pairing.code = add_label(pairing.root, FONT_MEDIUM, lv_color_white());
  lv_obj_align(pairing.code, LV_ALIGN_CENTER, 0, ui_px(102));
  lv_obj_t* hint = add_label(pairing.root, FONT_SMALL, lv_color_hex(0x888888));
  lv_label_set_text(hint, TXT_MATTER_HINT);
  lv_obj_align(hint, LV_ALIGN_CENTER, 0, ui_px(132));
  for (lv_obj_t* o : {pairing.root, quiet, pairing.qr}) make_inert(o);
  set_visible(pairing.root, false);
}

// While a picture is taken: a white ring along the screen edge and a small camera at the top, above everything, so a
// capture is never silent.
void build_camera_mark() {
  lv_obj_t* ring = lv_obj_create(screen);
  lv_obj_set_size(ring, SCREEN_W - ui_px(4), SCREEN_H - ui_px(4));
  lv_obj_center(ring);
  lv_obj_set_style_radius(ring, edge_radius(), 0);
  lv_obj_set_style_bg_opa(ring, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_color(ring, lv_color_white(), 0);
  lv_obj_set_style_border_width(ring, ui_px(5), 0);

  lv_obj_t* body = lv_obj_create(screen);
  lv_obj_set_size(body, ui_px(46), ui_px(32));
  lv_obj_align(body, LV_ALIGN_TOP_MID, 0, ui_px(34));
  lv_obj_set_style_radius(body, ui_px(6), 0);
  lv_obj_set_style_bg_color(body, lv_color_black(), 0);
  lv_obj_set_style_border_color(body, lv_color_white(), 0);
  lv_obj_set_style_border_width(body, ui_px(3), 0);
  lv_obj_set_style_pad_all(body, 0, 0);
  lv_obj_set_style_clip_corner(body, false, 0);
  lv_obj_t* lens = lv_obj_create(body);
  lv_obj_set_size(lens, ui_px(16), ui_px(16));
  lv_obj_center(lens);
  lv_obj_set_style_radius(lens, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(lens, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_color(lens, lv_color_white(), 0);
  lv_obj_set_style_border_width(lens, ui_px(3), 0);
  make_inert(lens);

  lv_obj_t* bump = lv_obj_create(screen);
  lv_obj_set_size(bump, ui_px(16), ui_px(6));
  lv_obj_align_to(bump, body, LV_ALIGN_OUT_TOP_MID, 0, ui_px(1));
  lv_obj_set_style_radius(bump, ui_px(2), 0);
  lv_obj_set_style_bg_color(bump, lv_color_white(), 0);
  lv_obj_set_style_border_width(bump, 0, 0);

  cameraMark[0] = ring;
  cameraMark[1] = body;
  cameraMark[2] = bump;
  for (lv_obj_t* o : cameraMark) {
    make_inert(o);
    set_visible(o, false);
  }
}

}  // namespace

// ==== public API ======================================================================================================
lv_color_t ui_accent() { return lv_color_hex(look.accent); }
lv_color_t ui_face_color() { return lv_color_hex(look.face); }
UiState ui_get_state() { return uiState; }

lv_obj_t* ui_mini_face(lv_obj_t* parent) {
  lv_obj_t* o = lv_obj_create(parent);
  lv_obj_remove_style_all(o);
  lv_obj_set_size(o, ui_px(110), ui_px(46));
  lv_obj_align(o, LV_ALIGN_TOP_MID, 0, ui_px(37));      // centred at (180, 60)
  make_inert(o);
  lv_obj_add_event_cb(o, paint_mini_face, LV_EVENT_DRAW_MAIN, nullptr);
  return o;
}

void ui_init() {
  UiLock lock;
  look.load();
  screen = lv_screen_active();
  lv_obj_set_style_bg_color(screen, lv_color_hex(UI_BG_RGB), 0);
  lv_obj_remove_flag(screen, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_event_cb(screen, on_click, LV_EVENT_CLICKED, nullptr);
  lv_obj_add_event_cb(screen, on_swipe, LV_EVENT_GESTURE, nullptr);
  lv_obj_add_event_cb(screen, on_press, LV_EVENT_PRESSED, nullptr);
  lv_obj_add_event_cb(screen, on_still_pressed, LV_EVENT_PRESSING, nullptr);
  lv_obj_add_event_cb(screen, on_release, LV_EVENT_RELEASED, nullptr);

  // Bottom to top: face, swipe screens, relay screens, banner, clock card, setup text, pairing card, agent cards,
  // camera mark.
  face.build(screen);
  face.blink.start_in(millis(), 1500);
  lv_timer_create(face_timer, 30, nullptr);
  faces_init(screen);
  ui_screens_init(screen);
  {
    Preferences nvs;
    nvs.begin("ui", true);
    chosenScreen = nvs.getUChar("face", FACE_EYES) % FACE_COUNT;
    nvs.end();
  }
  banner = add_label(screen, FONT_MEDIUM, ui_accent());
  lv_obj_align(banner, LV_ALIGN_BOTTOM_MID, 0, ui_px(-50));
  build_clock_card();
  setupText = add_label(screen, FONT_MEDIUM, lv_color_white());   // large enough to read the password
  lv_obj_set_style_text_align(setupText, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_align(setupText, LV_ALIGN_BOTTOM_MID, 0, ui_px(-40));
  build_pairing_card();
  ui_agent_init(screen);
  build_camera_mark();
}

void ui_set_state(UiState s) {
  UiLock lock;
  uiState = s;
  clockCard.hide();
  if (s != UI_IDLE) set_visible(pairing.root, false);   // a turn or the setup screen needs the face
  if (s != UI_IDLE && s != UI_PORTAL) face.blink.stop();
  const char* line = s == UI_LISTENING ? TXT_LISTENING : s == UI_SPEAKING ? look.name : "";
  lv_label_set_text(banner, line);
  ui_agent_state(s);
  // net_start_portal() must run first: it makes the password shown here.
  // Pairing mode uses the setup screen without a hotspot (no password): its text comes from ui_pair_text().
  if (s == UI_PORTAL && !net_portal_password().isEmpty())
    lv_label_set_text_fmt(setupText, TXT_PORTAL_FMT, net_portal_ssid().c_str(), net_portal_password().c_str());
  else if (s != UI_PORTAL) lv_label_set_text(setupText, "");
  show_current_view();
}

void ui_set_speaking_level(uint8_t level) { UiLock lock; face.speechTarget = level / 255.f; }
void ui_set_mic_level(uint8_t level) { UiLock lock; face.micTarget = level / 255.f; }

// The relay sends English condition words and Fahrenheit; i18n.h translates the words, TEMP_CELSIUS converts.
void ui_set_weather(const char* condition, int fahrenheit) {
  UiLock lock;
  for (auto& pair : TXT_WX)
    if (*pair[0] && !strcmp(condition, pair[0])) {
      condition = pair[1];
      break;
    }
#if TEMP_CELSIUS
  lv_label_set_text_fmt(clockCard.weather, "%s  %d\xC2\xB0" "C", condition, (int)lroundf((fahrenheit - 32) * 5 / 9.0f));
#else
  lv_label_set_text_fmt(clockCard.weather, "%s  %d\xC2\xB0" "F", condition, fahrenheit);
#endif
}

bool ui_tapped() {
  bool was = touch.tapped;
  touch.tapped = false;
  return was;
}

int ui_swipe() {
  int steps = touch.swipe;
  touch.swipe = 0;
  return steps;
}

int ui_hold_event() {
  int h = touch.hold;
  touch.hold = HOLD_NONE;
  return h;
}

void ui_loop() {
  UiLock lock;
  uint32_t now = millis();
  static uint32_t clockAt = 0;                           // the card's labels once a second
  tm t;
  if (now - clockAt > 1000 && getLocalTime(&t, 0)) {
    clockAt = now;
    clockCard.refresh(t);
  }
  if (clockCard.hideAt && ui_after(now, clockCard.hideAt)) clockCard.hide();
  faces_tick();
  if (ui_screens_changed()) show_current_view();
  ui_agent_loop();
}

void ui_show_card(uint32_t ms) {
  UiLock lock;
  set_visible(clockCard.root, true);
  clockCard.hideAt = millis() + ms;
}

// A ringing alarm or timer takes the screen (faces.cpp's alarm screen; a tap stops it) and closes the cards over it.
void ui_alarm(bool ring, const char* label) {
  UiLock lock;
  alarmRinging = ring;
  faces_set_caution(ring, label && !strcmp(label, "timer"));
  if (ring) {
    clockCard.hide();
    set_visible(pairing.root, false);
  }
  show_current_view();
}

void ui_show_face(int id) {
  UiLock lock;
  if (id < 0 || id >= FACE_COUNT) return;
  chosenScreen = id;
  show_current_view();
}

void ui_set_talk_left(float minutes, float limit) { UiLock lock; faces_set_talk_left(minutes, limit); }

void ui_banner(const char* text) { UiLock lock; lv_label_set_text(banner, text); }
void ui_pair_text(const char* text) { UiLock lock; lv_label_set_text(setupText, text); }

void ui_camera_mark(bool on) {
  UiLock lock;
  for (lv_obj_t* o : cameraMark) set_visible(o, on);
}

void ui_matter_card(bool show, const char* qr, const char* code) {
  UiLock lock;
  if (!show) {
    set_visible(pairing.root, false);
    return;
  }
  if (uiState != UI_IDLE) return;
  lv_qrcode_update(pairing.qr, qr, strlen(qr));
  lv_label_set_text(pairing.code, code);
  clockCard.hide();
  set_visible(pairing.root, true);
}

void ui_set_look(const char* name, uint32_t faceRgb, uint32_t accentRgb) {
  UiLock lock;
  if (faceRgb == look.face && accentRgb == look.accent && !strncmp(name, look.name, sizeof look.name - 1)) return;
  look.face = faceRgb;
  look.accent = accentRgb;
  if (*name) strlcpy(look.name, name, sizeof look.name);
  for (lv_obj_t* p : face.pupil) lv_obj_set_style_bg_color(p, lv_color_hex(look.face), 0);
  face.forget_last_frame();                              // the strokes pick up the colour on their next frame
  for (lv_obj_t* o : {banner, clockCard.date, pairing.title}) lv_obj_set_style_text_color(o, ui_accent(), 0);
  if (uiState == UI_SPEAKING) lv_label_set_text(banner, look.name);
  look.save();
}
