// Only the P4 build with both stacks can expose owner-authorized On/Off targets.
#pragma once
#include "config.h"
#include <sdkconfig.h>
#if defined(CHIP_P4) && defined(CONFIG_OPENTHREAD_BORDER_ROUTER) && defined(CONFIG_ESP_MATTER_CONTROLLER_ENABLE)
#define HUB_ENABLED 1
#include "hub_config.h"
void hub_begin();
bool hub_thread_running();
bool hub_revoke();
void hub_serial(const char* command);
const hub::Targets& hub_targets();
bool hub_targets_changed();
bool hub_switch(const char* name, bool on, int id);
void hub_disconnected();
bool hub_result(int& id, bool& ok);
#else
#define HUB_ENABLED 0
inline bool hub_thread_running() { return false; }
#endif
