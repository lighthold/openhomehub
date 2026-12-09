#pragma once
// The relay's extra swipe screens (ui_screens.cpp): pages the relay defines and the device only draws, after the idle
// screens of faces.h. relay_client.cpp feeds them; ui.cpp shows them. Every function takes the LVGL lock itself unless
// it says otherwise.
#include <ArduinoJson.h>
#include <lvgl.h>
#include <stdint.h>

void ui_screens_init(lv_obj_t* screen);             // ui_init(), lock held: the store (PSRAM) and the hidden page
void ui_screens_hello(JsonObject screens);          // hello's "screens": {"max","items","buttons"}; nothing if off
void ui_screen_set(JsonObjectConst screen);         // {"screen":{...}}: set or replace one
void ui_screen_remove(const char* id);              // {"screen_rm":id}
void ui_screens_clear();                            // the connection dropped: the relay sends them again after hello
// A button the owner pressed: the screen's id (cap bytes) and the button's index. Consumed when read.
bool ui_screen_take_button(char* id, size_t cap, int* button);

// For ui.cpp, lock held.
int  ui_screens_count();
bool ui_screens_changed();                          // something was set or removed since the last call
void ui_screens_show(int index);                    // draws page `index` (0 = the first relay screen); -1 hides it
