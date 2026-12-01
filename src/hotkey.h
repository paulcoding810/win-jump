#ifndef HOTKEY_H
#define HOTKEY_H

#include "config.h"
#include <CoreFoundation/CoreFoundation.h>
#include <stdbool.h>

typedef bool (*HotkeyCallback)(char key, void *userdata);

typedef struct {
  HotkeyCallback callback;
  void *userdata;
  CFRunLoopSourceRef source;
  CFMachPortRef tap;
  const unsigned *modifiers;
} HotkeyListener;

bool hotkey_init(HotkeyListener *listener, HotkeyCallback cb,
                 const unsigned *modifiers, void *userdata);
bool hotkey_start(HotkeyListener *listener);
void hotkey_stop(HotkeyListener *listener);
bool hotkey_can_create_tap(void);

#endif
