#import "hotkey.h"
#include "util.h"
#import <Carbon/Carbon.h>
#include <ctype.h>
#include <string.h>

#define HOTKEY_SIGNATURE 'wjmp'
#define MAX_HOTKEYS (MAX_BINDINGS + 1)

static HotkeyCallback g_callback;
static void *g_userdata;
static EventHotKeyRef g_refs[MAX_HOTKEYS];
static int g_ref_count;

static OSStatus hotkey_handler(EventHandlerCallRef next, EventRef event,
                               void *userdata) {
  (void)next;
  (void)userdata;
  EventHotKeyID id;
  if (GetEventParameter(event, kEventParamDirectObject, typeEventHotKeyID, NULL,
                        sizeof(id), NULL, &id) != noErr ||
      id.signature != HOTKEY_SIGNATURE)
    return eventNotHandledErr;
  log_debug("Hotkey triggered: %c", (char)id.id);
  if (g_callback)
    g_callback((char)id.id, g_userdata);
  return noErr;
}

bool hotkeys_install(HotkeyCallback cb, void *userdata) {
  g_callback = cb;
  g_userdata = userdata;
  EventTypeSpec spec = {kEventClassKeyboard, kEventHotKeyPressed};
  return InstallEventHandler(GetApplicationEventTarget(), hotkey_handler, 1,
                             &spec, NULL, NULL) == noErr;
}

static CFDataRef copy_layout_data(void) {
  TISInputSourceRef source = TISCopyCurrentKeyboardLayoutInputSource();
  CFDataRef data =
      source
          ? TISGetInputSourceProperty(source, kTISPropertyUnicodeKeyLayoutData)
          : NULL;
  if (!data) {
    if (source)
      CFRelease(source);
    source = TISCopyCurrentASCIICapableKeyboardLayoutInputSource();
    data = source ? TISGetInputSourceProperty(source,
                                              kTISPropertyUnicodeKeyLayoutData)
                  : NULL;
  }
  if (data)
    CFRetain(data);
  if (source)
    CFRelease(source);
  return data;
}

// Maps each character the current layout types without modifiers to its
// keycode, so bindings follow the layout (AZERTY, Dvorak, ...).
static void build_keymap(int map[128]) {
  for (int i = 0; i < 128; i++)
    map[i] = -1;

  CFDataRef data = copy_layout_data();
  if (!data) {
    log_message("No keyboard layout data; falling back to US keycodes");
    const struct {
      char c;
      int code;
    } us[] = {{'a', kVK_ANSI_A}, {'b', kVK_ANSI_B}, {'c', kVK_ANSI_C},
              {'d', kVK_ANSI_D}, {'e', kVK_ANSI_E}, {'f', kVK_ANSI_F},
              {'g', kVK_ANSI_G}, {'h', kVK_ANSI_H}, {'i', kVK_ANSI_I},
              {'j', kVK_ANSI_J}, {'k', kVK_ANSI_K}, {'l', kVK_ANSI_L},
              {'m', kVK_ANSI_M}, {'n', kVK_ANSI_N}, {'o', kVK_ANSI_O},
              {'p', kVK_ANSI_P}, {'q', kVK_ANSI_Q}, {'r', kVK_ANSI_R},
              {'s', kVK_ANSI_S}, {'t', kVK_ANSI_T}, {'u', kVK_ANSI_U},
              {'v', kVK_ANSI_V}, {'w', kVK_ANSI_W}, {'x', kVK_ANSI_X},
              {'y', kVK_ANSI_Y}, {'z', kVK_ANSI_Z}, {'-', kVK_ANSI_Minus}};
    for (size_t i = 0; i < sizeof(us) / sizeof(us[0]); i++)
      map[(int)us[i].c] = us[i].code;
    return;
  }

  const UCKeyboardLayout *layout =
      (const UCKeyboardLayout *)CFDataGetBytePtr(data);
  for (UInt16 code = 0; code < 128; code++) {
    UInt32 dead = 0;
    UniChar chars[4];
    UniCharCount len = 0;
    if (UCKeyTranslate(layout, code, kUCKeyActionDown, 0, LMGetKbdType(),
                       kUCKeyTranslateNoDeadKeysMask, &dead, 4, &len,
                       chars) != noErr ||
        len != 1 || chars[0] >= 128)
      continue;
    int c = tolower(chars[0]);
    if (map[c] < 0)
      map[c] = code;
  }
  CFRelease(data);
}

void hotkeys_unregister_all(void) {
  for (int i = 0; i < g_ref_count; i++)
    UnregisterEventHotKey(g_refs[i]);
  g_ref_count = 0;
}

static UInt32 carbon_modifiers(unsigned mods) {
  UInt32 out = 0;
  if (mods & MOD_CTRL)
    out |= controlKey;
  if (mods & MOD_OPTION)
    out |= optionKey;
  if (mods & MOD_CMD)
    out |= cmdKey;
  if (mods & MOD_SHIFT)
    out |= shiftKey;
  return out;
}

static bool register_key(char key, UInt32 mods, const int map[128]) {
  int code = map[(unsigned char)key];
  if (code < 0) {
    log_message("Key '%c' isn't on the current keyboard layout", key);
    return false;
  }
  EventHotKeyID id = {HOTKEY_SIGNATURE, (UInt32)key};
  EventHotKeyRef ref;
  OSStatus st = RegisterEventHotKey((UInt32)code, mods, id,
                                    GetApplicationEventTarget(), 0, &ref);
  if (st != noErr) {
    log_message("Can't register hotkey '%c' (error %d); another app may own "
                "it",
                key, (int)st);
    return false;
  }
  g_refs[g_ref_count++] = ref;
  return true;
}

int hotkeys_register(const Config *cfg, char *failed, size_t failed_len) {
  hotkeys_unregister_all();
  int map[128];
  build_keymap(map);
  UInt32 mods = carbon_modifiers(cfg->modifiers);

  int failures = 0;
  if (failed && failed_len)
    failed[0] = '\0';
  for (int i = 0; i <= cfg->count; i++) {
    char key = i < cfg->count ? cfg->bindings[i].key : cfg->back_key;
    if (register_key(key, mods, map))
      continue;
    failures++;
    if (failed) {
      size_t n = strlen(failed);
      if (n + 2 < failed_len) {
        failed[n] = key;
        failed[n + 1] = '\0';
      }
    }
  }

  char desc[64];
  config_format_modifiers(cfg->modifiers, desc, sizeof(desc));
  log_message("Registered %d hotkeys (%s)%s", g_ref_count, desc,
              failures ? ", some failed" : "");
  return failures;
}
