#ifndef HOTKEY_H
#define HOTKEY_H

#include <stdbool.h>
#include <CoreFoundation/CoreFoundation.h>
#include "config.h"

typedef void (*HotkeyCallback)(char key, void *userdata);

typedef struct {
    HotkeyCallback callback;
    void *userdata;
    CFRunLoopSourceRef source;
    CFMachPortRef tap;
} HotkeyListener;

bool hotkey_init(HotkeyListener *listener, HotkeyCallback cb, void *userdata);
bool hotkey_start(HotkeyListener *listener);
void hotkey_stop(HotkeyListener *listener);
void hotkey_set_interactive(bool interactive);

#endif
