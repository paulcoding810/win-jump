#ifndef HOTKEY_H
#define HOTKEY_H

#include "config.h"
#include <stdbool.h>
#include <stddef.h>

typedef void (*HotkeyCallback)(char key, void *userdata);

bool hotkeys_install(HotkeyCallback cb, void *userdata);
int hotkeys_register(const Config *cfg, char *failed, size_t failed_len);
void hotkeys_unregister_all(void);

#endif
