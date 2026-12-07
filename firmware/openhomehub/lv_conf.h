// LVGL 9.3 settings for OpenHomeHub. Only what differs from LVGL's defaults is set here; lv_conf_internal.h fills in
// every other option with the value of LVGL's own lv_conf_template.h (build.sh passes -DLV_CONF_INCLUDE_SIMPLE and
// this folder as an include path).
#ifndef LV_CONF_H
#define LV_CONF_H

// LVGL allocates from the C heap, so its buffers and layers can use PSRAM; the built-in 64 KB pool is too small for
// the screen's layers.
#define LV_USE_STDLIB_MALLOC LV_STDLIB_CLIB

// Text uses the board's OpenMono sizes (fonts/, lvgl_port.cpp ui_font); LVGL's Montserrat is not linked in.
#define LV_FONT_MONTSERRAT_14 0
#define LV_FONT_CUSTOM_DECLARE LV_FONT_DECLARE(ui_font_small) LV_FONT_DECLARE(ui_font_medium) LV_FONT_DECLARE(ui_font_clock)
#define LV_FONT_DEFAULT &ui_font_small

// The Matter pairing card shows its QR code (ui.cpp ui_matter_card).
#define LV_USE_QRCODE 1

// Defaults this firmware relies on, stated so a change of LVGL's defaults shows up here: RGB565, no float API, round
// line ends and arcs in the software renderer, no OS integration (lvgl_port.cpp locks around every call), no log.
#define LV_COLOR_DEPTH 16
#define LV_USE_FLOAT 0
#define LV_DRAW_SW_COMPLEX 1
#define LV_USE_OS LV_OS_NONE
#define LV_USE_LOG 0

#endif
