#include "hotkey.h"
#include "util.h"
#include <ApplicationServices/ApplicationServices.h>
#include <Carbon/Carbon.h>
#include <unistd.h>

static CGEventRef event_tap_callback(CGEventTapProxy proxy, CGEventType type,
                                     CGEventRef event, void *refcon) {
  HotkeyListener *listener = (HotkeyListener *)refcon;

  if (type == kCGEventTapDisabledByTimeout) {
    // Tap was disabled because the callback was too slow; re-enable it.
    log_message("Event tap disabled by timeout, re-enabling");
    CGEventTapEnable(listener->tap, true);
    return event;
  }

  if (type == kCGEventTapDisabledByUserInput) {
    // Accessibility was revoked. The timer will detect this and stop the
    // daemon cleanly. Do NOT consume the event (event is NULL here anyway).
    log_message("Event tap disabled by user (accessibility revoked)");
    return event;
  }

  if (type != kCGEventKeyDown) {
    return event;
  }

  // Modifier keys fire kCGEventFlagsChanged, not kCGEventKeyDown, so read
  // the held set from the event flags.
  CGEventFlags flags = CGEventGetFlags(event);
  unsigned mods = 0;
  if (flags & kCGEventFlagMaskControl)
    mods |= MOD_CTRL;
  if (flags & kCGEventFlagMaskAlternate)
    mods |= MOD_OPTION;
  if (flags & kCGEventFlagMaskCommand)
    mods |= MOD_CMD;
  if (flags & kCGEventFlagMaskShift)
    mods |= MOD_SHIFT;

  if (!listener->modifiers || mods != *listener->modifiers) {
    return event;
  }

  CGKeyCode keycode =
      CGEventGetIntegerValueField(event, kCGKeyboardEventKeycode);

  // macOS ANSI keycodes are not sequential by letter; use a lookup table.
  static const char keycode_map[128] = {
      [0x00] = 'a', [0x01] = 's', [0x02] = 'd', [0x03] = 'f', [0x04] = 'h',
      [0x05] = 'g', [0x06] = 'z', [0x07] = 'x', [0x08] = 'c', [0x09] = 'v',
      [0x0B] = 'b', [0x0C] = 'q', [0x0D] = 'w', [0x0E] = 'e', [0x0F] = 'r',
      [0x10] = 'y', [0x11] = 't', [0x1F] = 'o', [0x20] = 'u', [0x22] = 'i',
      [0x23] = 'p', [0x25] = 'l', [0x26] = 'j', [0x28] = 'k', [0x2D] = 'n',
      [0x2E] = 'm',
      [0x1B] = '-', // minus key (previous app)
  };

  char key = (keycode < 128) ? keycode_map[keycode] : 0;
  if (!key) {
    log_debug("Trigger + unmapped keycode=%d", keycode);
    return event;
  }
  log_debug("Hotkey triggered: %c", key);

  if (listener->callback && listener->callback(key, listener->userdata)) {
    return NULL; // consumed
  }

  return event; // not handled — pass through
}

bool hotkey_init(HotkeyListener *listener, HotkeyCallback cb,
                 const unsigned *modifiers, void *userdata) {
  listener->callback = cb;
  listener->modifiers = modifiers;
  listener->userdata = userdata;
  listener->tap = NULL;
  listener->source = NULL;

  if (!check_accessibility_permission()) {
    log_message("Accessibility permission not granted");
    return false;
  }

  CGEventMask event_mask = CGEventMaskBit(kCGEventKeyDown);

  listener->tap = CGEventTapCreate(kCGSessionEventTap, kCGHeadInsertEventTap,
                                   kCGEventTapOptionDefault, event_mask,
                                   event_tap_callback, listener);

  if (!listener->tap) {
    log_message("Failed to create event tap");
    return false;
  }

  listener->source =
      CFMachPortCreateRunLoopSource(kCFAllocatorDefault, listener->tap, 0);
  if (!listener->source) {
    CFRelease(listener->tap);
    listener->tap = NULL;
    log_message("Failed to create run loop source");
    return false;
  }

  return true;
}

bool hotkey_start(HotkeyListener *listener) {
  if (!listener->tap || !listener->source) {
    return false;
  }

  CFRunLoopRef run_loop = CFRunLoopGetCurrent();
  CFRunLoopAddSource(run_loop, listener->source, kCFRunLoopCommonModes);
  CGEventTapEnable(listener->tap, true);

  char mods[64];
  config_format_modifiers(*listener->modifiers, mods, sizeof(mods));
  log_message("Hotkey listener started (%s)", mods);
  return true;
}

void hotkey_stop(HotkeyListener *listener) {
  if (listener->tap) {
    CGEventTapEnable(listener->tap, false);
    CFRelease(listener->tap);
    listener->tap = NULL;
  }
  if (listener->source) {
    CFRunLoopRemoveSource(CFRunLoopGetCurrent(), listener->source,
                          kCFRunLoopCommonModes);
    CFRelease(listener->source);
    listener->source = NULL;
  }
  log_message("Hotkey listener stopped");
}

bool hotkey_can_create_tap(void) {
  CFMachPortRef tap = CGEventTapCreate(
      kCGSessionEventTap, kCGHeadInsertEventTap, kCGEventTapOptionListenOnly,
      CGEventMaskBit(kCGEventKeyDown), event_tap_callback, NULL);
  if (!tap)
    return false;
  CFMachPortInvalidate(tap);
  CFRelease(tap);
  return true;
}
