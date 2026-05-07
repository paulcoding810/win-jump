#include "hotkey.h"
#include "util.h"
#include <ApplicationServices/ApplicationServices.h>
#include <Carbon/Carbon.h>
#include <unistd.h>
#include <stdarg.h>

static bool interactive_mode = false;

void hotkey_set_interactive(bool interactive) {
    interactive_mode = interactive;
}

static void hotkey_vlog(const char *fmt, va_list args) {
    // Log to file
    FILE *f = fopen(get_log_path(), "a");
    if (f) {
        vfprintf(f, fmt, args);
        fputc('\n', f);
        fclose(f);
    }
    
    // Log to terminal if interactive
    if (interactive_mode) {
        vfprintf(stderr, fmt, args);
        fprintf(stderr, "\n");
    }
}

static void hotkey_log(const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    hotkey_vlog(fmt, args);
    va_end(args);
}

static CGEventRef event_tap_callback(CGEventTapProxy proxy, CGEventType type,
                                      CGEventRef event, void *refcon) {
    HotkeyListener *listener = (HotkeyListener *)refcon;
    
    if (type == kCGEventTapDisabledByTimeout) {
        // Tap was disabled because the callback was too slow; re-enable it.
        hotkey_log("Event tap disabled by timeout, re-enabling");
        CGEventTapEnable(listener->tap, true);
        return event;
    }

    if (type == kCGEventTapDisabledByUserInput) {
        // Accessibility was revoked. The timer will detect this and stop the
        // daemon cleanly. Do NOT consume the event (event is NULL here anyway).
        hotkey_log("Event tap disabled by user (accessibility revoked)");
        return event;
    }

    if (type != kCGEventKeyDown) {
        return event;
    }

    CGKeyCode keycode = CGEventGetIntegerValueField(event, kCGKeyboardEventKeycode);
    hotkey_log("Key down: keycode=%d (0x%02X)", keycode, keycode);

    // Check modifiers directly from event flags (modifier keys fire kCGEventFlagsChanged,
    // not kCGEventKeyDown, so manual state tracking does not work).
    CGEventFlags flags = CGEventGetFlags(event);
    bool ctrl_down   = (flags & kCGEventFlagMaskControl)   != 0;
    bool option_down = (flags & kCGEventFlagMaskAlternate) != 0;

    if (!ctrl_down || !option_down) {
        return event;
    }
    
    // macOS ANSI keycodes are not sequential by letter; use a lookup table.
    static const char keycode_map[128] = {
        [0x00] = 'a', [0x01] = 's', [0x02] = 'd', [0x03] = 'f',
        [0x04] = 'h', [0x05] = 'g', [0x06] = 'z', [0x07] = 'x',
        [0x08] = 'c', [0x09] = 'v', [0x0B] = 'b', [0x0C] = 'q',
        [0x0D] = 'w', [0x0E] = 'e', [0x0F] = 'r', [0x10] = 'y',
        [0x11] = 't', [0x1F] = 'o', [0x20] = 'u', [0x22] = 'i',
        [0x23] = 'p', [0x25] = 'l', [0x26] = 'j', [0x28] = 'k',
        [0x2D] = 'n', [0x2E] = 'm',
        [0x1B] = '-',  // minus key (previous app)
    };

    char key = (keycode < 128) ? keycode_map[keycode] : 0;
    if (!key) {
        hotkey_log("Left Ctrl+Option + unbound keycode=%d", keycode);
        return event;
    }
    hotkey_log("Hotkey triggered: ctrl+option+%c (keycode=%d)", key, keycode);
    
    if (listener->callback && listener->callback(key, listener->userdata)) {
        return NULL;  // consumed
    }

    return event;  // not handled — pass through
}

bool hotkey_init(HotkeyListener *listener, HotkeyCallback cb, void *userdata) {
    listener->callback = cb;
    listener->userdata = userdata;
    listener->tap = NULL;
    listener->source = NULL;
    
    if (!check_accessibility_permission()) {
        hotkey_log("Accessibility permission not granted");
        return false;
    }
    
    CGEventMask event_mask = CGEventMaskBit(kCGEventKeyDown);
    
    listener->tap = CGEventTapCreate(
        kCGSessionEventTap,
        kCGHeadInsertEventTap,
        kCGEventTapOptionDefault,
        event_mask,
        event_tap_callback,
        listener
    );
    
    if (!listener->tap) {
        hotkey_log("Failed to create event tap");
        return false;
    }
    
    listener->source = CFMachPortCreateRunLoopSource(kCFAllocatorDefault, listener->tap, 0);
    if (!listener->source) {
        CFRelease(listener->tap);
        listener->tap = NULL;
        hotkey_log("Failed to create run loop source");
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
    
    hotkey_log("Hotkey listener started (Left Ctrl+Option)");
    return true;
}

void hotkey_stop(HotkeyListener *listener) {
    if (listener->tap) {
        CGEventTapEnable(listener->tap, false);
        CFRelease(listener->tap);
        listener->tap = NULL;
    }
    if (listener->source) {
        CFRunLoopRemoveSource(CFRunLoopGetCurrent(), listener->source, kCFRunLoopCommonModes);
        CFRelease(listener->source);
        listener->source = NULL;
    }
    hotkey_log("Hotkey listener stopped");
}
