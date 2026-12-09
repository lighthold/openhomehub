// The relay's extra swipe screens: extensions without a firmware build. The relay (relay/src/screens.ts) defines each
// page as a title, a few items from a fixed set (a big value, a line of text, a list row with a status dot, a bar) and
// up to SCREEN_BUTTONS buttons; this file only draws them, in the amber palette of the idle screens (faces.cpp). A
// button press goes back to the relay as the page id and the button's index, and the relay asks the agent its fixed
// question.
// Nothing on a page runs code or opens anything on the device.
//
// The pages live in a screens::Store (screens.h, tested on the host by screens_host/) in PSRAM. One page is drawn at a
// time onto one container, rebuilt when it changes; the others cost no LVGL objects. The layout is fixed per screen
// shape: the title on top, the items centred in the space between, the buttons at the bottom, all inside the circle on
// the round boards. A big value uses the clock font when its characters are in it (digits and ":.,+-%" only:
// tools/make_ui_fonts.sh) and it fits; when the items are too tall, the last big values take the medium font first,
// then items are left out from the end.
// The relay sends only characters the fonts hold (relay/src/logic.ts screenText); screens.h still cuts every text to
// its limit at a character boundary and drops control characters and broken UTF-8.
#include "ui_screens.h"
#include <esp_heap_caps.h>
#include <math.h>
#include <string.h>
#include "board.h"
#include "config.h"
#include "screens.h"
#include "ui_util.h"

namespace {

using Store = screens::Store<SCREENS_MAX, SCREEN_ITEMS, SCREEN_BUTTONS>;
using Page = Store::Page;

const lv_color_t kGround = lv_color_hex(UI_BG_RGB);
const lv_color_t kAmber  = lv_color_hex(0xFFC56B);   // faces.cpp's palette
const lv_color_t kCoral  = lv_color_hex(0xFF6A3D);
const lv_color_t kMuted  = lv_color_hex(0xB08850);   // amber at about two thirds: labels and secondary values
const lv_color_t kDim    = lv_color_hex(0x5C4730);
const lv_color_t kFaint  = lv_color_hex(0x2B231A);

Store* store = nullptr;
lv_obj_t* root = nullptr;
int shownIndex = -1;                 // the page drawn now, -1 none
uint32_t shownVersion = 0, seenVersion = 0;
char shownId[screens::kIdChars + 1] = "";
char pressedId[screens::kIdChars + 1] = "";
int pressedButton = -1;

// The layout in 360-unit design space (ui_px), measured from the screen's centre.
struct Layout {
  float width, titleY, titleWidth, top, bottomButtons, bottomNoButtons, buttonY, buttonH;
};
#if SCREEN_ROUND
constexpr Layout kLayout = {270, -128, 220, -106, 66, 112, 96, 48};   // every corner stays inside the circle
#else
constexpr Layout kLayout = {320, -146, 320, -124, 92, 146, 122, 48};
#endif

const lv_font_t* font(UiFont f) { return ui_font(f); }
int32_t line(UiFont f) { return lv_font_get_line_height(font(f)); }
int32_t text_width(const char* s, UiFont f) { return lv_text_get_width(s, strlen(s), font(f), 0); }

bool clock_glyphs(const char* s) {
  if (!*s) return false;
  for (; *s; s++)
    if (!strchr("0123456789:.,+-%", *s)) return false;
  return true;
}

lv_obj_t* label(lv_obj_t* parent, const char* text, UiFont f, lv_color_t color, int32_t w, lv_text_align_t align) {
  lv_obj_t* l = lv_label_create(parent);
  lv_obj_set_style_text_font(l, font(f), 0);
  lv_obj_set_style_text_color(l, color, 0);
  lv_obj_set_style_text_align(l, align, 0);
  lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_DOTS);
  lv_obj_set_size(l, w, line(f));                    // one line, cut with an ellipsis
  lv_label_set_text(l, text);
  return l;
}

lv_obj_t* box(lv_obj_t* parent, int32_t x, int32_t y, int32_t w, int32_t h, lv_color_t color, int32_t radius) {
  lv_obj_t* o = lv_obj_create(parent);
  lv_obj_remove_style_all(o);
  lv_obj_set_pos(o, x, y);
  lv_obj_set_size(o, w, h);
  lv_obj_set_style_bg_color(o, color, 0);
  lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(o, radius, 0);
  lv_obj_remove_flag(o, (lv_obj_flag_t)(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE));
  return o;
}

// How tall an item is, in panel pixels, with its value in `big` (value items only).
int32_t item_height(const screens::Item& it, UiFont big) {
  switch (it.kind) {
    case screens::KIND_VALUE: return (*it.text ? line(FONT_SMALL) : 0) + line(big);
    case screens::KIND_BAR: return line(FONT_SMALL) + ui_px(4) + ui_px(8);
    default: return line(FONT_SMALL);
  }
}

bool value_fits_clock(const screens::Item& it, int32_t w) {
  if (!clock_glyphs(it.value)) return false;
  int32_t unit = *it.unit ? ui_px(6) + text_width(it.unit, FONT_SMALL) : 0;
  return text_width(it.value, FONT_CLOCK) + unit <= w;
}

// Draws one item with its top-left at (x, y) and returns its height; `clock`: a value item's value in the clock font.
int32_t draw_item(lv_obj_t* parent, const screens::Item& it, int32_t x, int32_t y, int32_t w, bool clock) {
  int32_t hS = line(FONT_SMALL);
  switch (it.kind) {
    case screens::KIND_VALUE: {
      int32_t top = y;
      if (*it.text) {
        lv_obj_set_pos(label(parent, it.text, FONT_SMALL, kMuted, w, LV_TEXT_ALIGN_CENTER), x, y);
        top += hS;
      }
      UiFont big = clock ? FONT_CLOCK : FONT_MEDIUM;
      int32_t gap = *it.unit ? ui_px(6) : 0;
      int32_t wu = *it.unit ? text_width(it.unit, FONT_SMALL) : 0;
      int32_t wv = LV_MIN(text_width(it.value, big), w - gap - wu);
      int32_t left = x + (w - wv - gap - wu) / 2;
      lv_obj_set_pos(label(parent, it.value, big, kAmber, wv + 1, LV_TEXT_ALIGN_LEFT), left, top);
      if (*it.unit) {                                // on the value's baseline
        const lv_font_t *fb = font(big), *fs = font(FONT_SMALL);
        int32_t baseline = top + fb->line_height - fb->base_line;
        lv_obj_set_pos(label(parent, it.unit, FONT_SMALL, kMuted, wu + 1, LV_TEXT_ALIGN_LEFT), left + wv + gap,
                       baseline - (fs->line_height - fs->base_line));
      }
      return top - y + line(big);
    }
    case screens::KIND_TEXT:
      lv_obj_set_pos(label(parent, it.text, FONT_SMALL, kAmber, w, LV_TEXT_ALIGN_CENTER), x, y);
      return hS;
    case screens::KIND_ROW: {
      int32_t d = ui_px(10), gap = ui_px(8);
      lv_color_t c = it.dot == screens::DOT_WARN ? kCoral : it.dot == screens::DOT_ON ? kAmber : kDim;
      int32_t textX = x;
      if (it.dot != screens::DOT_NONE) {
        box(parent, x, y + (hS - d) / 2, d, d, c, LV_RADIUS_CIRCLE);
        textX += d + gap;
      }
      int32_t wv = *it.value ? text_width(it.value, FONT_SMALL) + 1 : 0;
      if (wv) lv_obj_set_pos(label(parent, it.value, FONT_SMALL, kMuted, wv, LV_TEXT_ALIGN_RIGHT), x + w - wv, y);
      int32_t wt = x + w - (wv ? wv + gap : 0) - textX;
      lv_color_t tc = it.dot == screens::DOT_OFF ? kMuted : kAmber;                 // a finished row steps back
      if (wt > 0) lv_obj_set_pos(label(parent, it.text, FONT_SMALL, tc, wt, LV_TEXT_ALIGN_LEFT), textX, y);
      return hS;
    }
    case screens::KIND_BAR: {
      int32_t wv = *it.value ? text_width(it.value, FONT_SMALL) + 1 : 0;
      if (wv) lv_obj_set_pos(label(parent, it.value, FONT_SMALL, kMuted, wv, LV_TEXT_ALIGN_RIGHT), x + w - wv, y);
      int32_t wt = w - (wv ? wv + ui_px(8) : 0);
      lv_obj_set_pos(label(parent, it.text, FONT_SMALL, kAmber, wt, LV_TEXT_ALIGN_LEFT), x, y);
      int32_t by = y + hS + ui_px(4), bh = ui_px(8);
      box(parent, x, by, w, bh, kFaint, bh / 2);
      int32_t fill = w * it.percent / 100;
      if (fill > 0) box(parent, x, by, LV_MAX(fill, bh), bh, kAmber, bh / 2);
      return hS + ui_px(4) + bh;
    }
    default:
      return 0;
  }
}

void on_button(lv_event_t* e) {                      // LVGL task, lock held
  if (!*shownId) return;
  strncpy(pressedId, shownId, sizeof pressedId - 1);
  pressedButton = (int)(intptr_t)lv_event_get_user_data(e);
}

void draw_buttons(const Page& p, int32_t cx, int32_t cy) {
  int n = p.buttons;
  int32_t gap = ui_px(14), h = ui_px(kLayout.buttonH);
  int32_t w = n == 1 ? ui_px(180) : (ui_px(254) - gap) / 2;
  int32_t x0 = cx - (n * w + (n - 1) * gap) / 2;
  for (int i = 0; i < n; i++) {
    lv_obj_t* b = lv_button_create(root);
    lv_obj_set_pos(b, x0 + i * (w + gap), cy - h / 2);
    lv_obj_set_size(b, w, h);
    lv_obj_set_style_bg_color(b, kAmber, 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_TRANSP, 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_40, LV_STATE_PRESSED);
    lv_obj_set_style_border_color(b, kAmber, 0);
    lv_obj_set_style_border_width(b, LV_MAX(1, ui_px(2.5f)), 0);
    lv_obj_set_style_radius(b, h / 2, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_set_style_pad_all(b, 0, 0);
    lv_obj_t* l = label(b, p.button[i], FONT_SMALL, kAmber, w - ui_px(16), LV_TEXT_ALIGN_CENTER);
    lv_obj_center(l);
    lv_obj_add_event_cb(b, on_button, LV_EVENT_CLICKED, (void*)(intptr_t)i);
  }
}

void build(const Page& p) {
  lv_obj_clean(root);
  int32_t cx = SCREEN_W / 2, cy = SCREEN_H / 2;
  int32_t w = ui_px(kLayout.width), x = cx - w / 2;
  int32_t tw = ui_px(kLayout.titleWidth);
  lv_obj_t* title = label(root, p.title, FONT_MEDIUM, kAmber, tw, LV_TEXT_ALIGN_CENTER);
  lv_obj_set_pos(title, cx - tw / 2, cy + ui_px(kLayout.titleY) - line(FONT_MEDIUM) / 2);

  int32_t top = cy + ui_px(kLayout.top);
  int32_t bottom = cy + ui_px(p.buttons ? kLayout.bottomButtons : kLayout.bottomNoButtons);
  int32_t room = bottom - top, gap = ui_px(8);
  // Big values in the clock font where it fits; when the items do not fit, the last ones take the medium font first,
  // then items are left out from the end.
  bool clock[SCREEN_ITEMS];
  for (int i = 0; i < p.items; i++) clock[i] = p.item[i].kind == screens::KIND_VALUE && value_fits_clock(p.item[i], w);
  auto height = [&](int n) {
    int32_t h = 0;
    for (int i = 0; i < n; i++) h += item_height(p.item[i], clock[i] ? FONT_CLOCK : FONT_MEDIUM) + (i ? gap : 0);
    return h;
  };
  for (int i = p.items - 1; i >= 0 && height(p.items) > room; i--) clock[i] = false;
  int fit = p.items;
  while (fit > 0 && height(fit) > room) fit--;
  int32_t y = top + (room - height(fit)) / 2;
  for (int i = 0; i < fit; i++) y += draw_item(root, p.item[i], x, y, w, clock[i]) + gap;
  if (p.buttons) draw_buttons(p, cx, cy + ui_px(kLayout.buttonY));
}

}  // namespace

void ui_screens_init(lv_obj_t* screen) {
  store = (Store*)heap_caps_calloc(1, sizeof(Store), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!store) store = (Store*)calloc(1, sizeof(Store));
  root = lv_obj_create(screen);
  lv_obj_remove_style_all(root);
  lv_obj_set_size(root, SCREEN_W, SCREEN_H);
  lv_obj_set_pos(root, 0, 0);
  lv_obj_set_style_bg_color(root, kGround, 0);
  lv_obj_set_style_bg_opa(root, LV_OPA_COVER, 0);
  lv_obj_remove_flag(root, (lv_obj_flag_t)(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE));   // taps reach the screen
  lv_obj_add_flag(root, LV_OBJ_FLAG_HIDDEN);
  if (!store) Serial.println("[screens] no memory: relay screens are off");
}

void ui_screens_hello(JsonObject screens) {
  if (!store) return;
  screens["max"] = SCREENS_MAX;
  screens["items"] = SCREEN_ITEMS;
  screens["buttons"] = SCREEN_BUTTONS;
}

void ui_screen_set(JsonObjectConst m) {
  UiLock lock;
  if (!store) return;
  Page* p = store->begin(m["id"] | "", m["title"] | "");
  if (!p) {
    Serial.println("[screens] refused (full or a bad id)");
    return;
  }
  for (JsonObjectConst it : m["items"].as<JsonArrayConst>()) {
    screens::Kind kind = screens::kind_of(it["t"] | "");
    bool labelled = kind == screens::KIND_VALUE || kind == screens::KIND_BAR;
    const char* text = labelled ? (it["l"] | "") : (it["x"] | "");
    Store::add_item(p, kind, text, it["v"] | "", it["u"] | "", it["d"] | "", lroundf(it["p"] | 0.0f));
  }
  for (JsonVariantConst b : m["buttons"].as<JsonArrayConst>()) Store::add_button(p, b | "");
}

void ui_screen_remove(const char* id) {
  UiLock lock;
  if (store && id) store->remove(id);
}

void ui_screens_clear() {
  UiLock lock;
  if (store) store->clear();
  pressedButton = -1;
}

bool ui_screen_take_button(char* id, size_t cap, int* button) {
  UiLock lock;
  if (pressedButton < 0) return false;
  screens::copy_text(id, cap, pressedId, screens::kIdChars);
  *button = pressedButton;
  pressedButton = -1;
  return true;
}

int ui_screens_count() { return store ? store->count : 0; }

bool ui_screens_changed() {
  if (!store || store->version == seenVersion) return false;
  seenVersion = store->version;
  return true;
}

void ui_screens_show(int index) {
  if (!root) return;
  if (!store || index < 0 || index >= store->count) {
    if (shownIndex >= 0) lv_obj_clean(root);
    shownIndex = -1;
    *shownId = 0;
    lv_obj_add_flag(root, LV_OBJ_FLAG_HIDDEN);
    return;
  }
  if (index != shownIndex || store->version != shownVersion) {
    build(store->page[index]);
    shownIndex = index;
    shownVersion = store->version;
    strncpy(shownId, store->page[index].id, sizeof shownId - 1);
  }
  lv_obj_remove_flag(root, LV_OBJ_FLAG_HIDDEN);
}
