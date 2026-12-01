#import "switcher.h"
#include "config.h"
#include "util.h"
#import <ApplicationServices/ApplicationServices.h>
#import <Cocoa/Cocoa.h>
#include <stdlib.h>
#include <string.h>

#define MAX_HISTORY 50

static NSURL *url_for_bundle_id(NSString *bid) {
  return
      [[NSWorkspace sharedWorkspace] URLForApplicationWithBundleIdentifier:bid];
}

static NSArray<NSURL *> *installed_app_urls(void) {
  NSMutableArray<NSURL *> *result = [NSMutableArray array];
  NSFileManager *fm = [NSFileManager defaultManager];
  NSArray<NSString *> *dirs = @[
    @"/Applications", @"/Applications/Utilities", @"/System/Applications",
    @"/System/Applications/Utilities",
    [NSHomeDirectory() stringByAppendingPathComponent:@"Applications"]
  ];
  for (NSString *dir in dirs) {
    for (NSString *name in [fm contentsOfDirectoryAtPath:dir error:nil]) {
      if ([name.pathExtension isEqualToString:@"app"])
        [result
            addObject:[NSURL fileURLWithPath:
                                 [dir stringByAppendingPathComponent:name]]];
    }
  }
  return result;
}

static NSString *app_display_name(NSURL *url) {
  return url.lastPathComponent.stringByDeletingPathExtension;
}

@interface SwitcherImpl : NSObject {
  char _history[MAX_HISTORY][MAX_BUNDLE_ID];
  int _history_count;
  BOOL _self_initiated;
  // window cycling state
  char _cycle_bundle_id[MAX_BUNDLE_ID];
  int _cycle_index; // index of the window to raise on next cycle press
  NSMutableDictionary<NSString *, NSString *> *_resolved_names;
  BOOL _warned_no_ax;
}
- (bool)activateApp:(const char *)bundle_id;
- (bool)activatePrevious;
- (void)clearCache;
@end

@implementation SwitcherImpl

- (instancetype)init {
  self = [super init];
  if (self) {
    _history_count = 0;
    _self_initiated = NO;
    _cycle_bundle_id[0] = '\0';
    _cycle_index = 1;
    _resolved_names = [NSMutableDictionary dictionary];

    [[NSWorkspace sharedWorkspace].notificationCenter
        addObserver:self
           selector:@selector(appActivated:)
               name:NSWorkspaceDidActivateApplicationNotification
             object:nil];
  }
  return self;
}

- (void)dealloc {
  [[NSWorkspace sharedWorkspace].notificationCenter removeObserver:self];
}

- (void)appActivated:(NSNotification *)notification {
  if (_self_initiated) {
    _self_initiated = NO;
    return;
  }

  NSRunningApplication *app = notification.userInfo[NSWorkspaceApplicationKey];
  if (!app)
    return;

  NSString *bundleId = app.bundleIdentifier;
  if (!bundleId)
    return;

  // Reset cycle state when a different app is activated (e.g., via Cmd+Tab,
  // clicking, or any other mechanism). This prevents stale cycle state from
  // causing unexpected behavior.
  const char *bid = bundleId.UTF8String;
  if (strcmp(bid, _cycle_bundle_id) != 0) {
    _cycle_bundle_id[0] = '\0';
    _cycle_index = 1;
  }

  [self pushHistory:bid];
}

- (void)pushHistory:(const char *)bundle_id {
  if (_history_count > 0 &&
      strcmp(_history[_history_count - 1], bundle_id) == 0) {
    return;
  }

  if (_history_count >= MAX_HISTORY) {
    for (int i = 1; i < MAX_HISTORY; i++) {
      strcpy(_history[i - 1], _history[i]);
    }
    _history_count--;
  }

  strcpy(_history[_history_count], bundle_id);
  _history_count++;
}

// Raises windows[index] and switches to its Space (handles fullscreen).
// Wraps index into [1, count-1]. Returns index used, or -1 if only one window.
- (int)raiseWindowAtIndex:(int)index forApp:(NSRunningApplication *)app {
  AXUIElementRef axApp = AXUIElementCreateApplication(app.processIdentifier);
  CFArrayRef windows = NULL;
  AXUIElementCopyAttributeValue(axApp, kAXWindowsAttribute,
                                (CFTypeRef *)&windows);

  int used = -1;
  if (windows) {
    CFIndex count = CFArrayGetCount(windows);
    if (count > 1) {
      int idx = ((index - 1) % (int)(count - 1)) + 1; // wrap into [1, count-1]
      AXUIElementRef win = (AXUIElementRef)CFArrayGetValueAtIndex(windows, idx);
      // Set the target window as focused so macOS knows which Space to switch
      // to. kAXRaiseAction alone only reorders within the current Space.
      AXUIElementSetAttributeValue(win, kAXMainAttribute, kCFBooleanTrue);
      AXUIElementSetAttributeValue(axApp, kAXFocusedWindowAttribute, win);
      [app activateWithOptions:0];
      used = idx;
    }
    CFRelease(windows);
  }
  CFRelease(axApp);
  return used;
}

- (bool)activateApp:(const char *)bundle_id {
  @autoreleasepool {
    NSString *bid = [NSString stringWithUTF8String:bundle_id];

    NSArray *apps =
        [NSRunningApplication runningApplicationsWithBundleIdentifier:bid];

    if (apps.count > 0) {
      NSRunningApplication *app = apps.firstObject;

      if (app.active && strcmp(bundle_id, _cycle_bundle_id) == 0) {
        // Same app pressed again while already frontmost — cycle to next
        // window.
        if (!check_accessibility_permission()) {
          if (!_warned_no_ax)
            log_message("Window cycling needs Accessibility ('winjump trust')");
          _warned_no_ax = YES;
          return NO;
        }
        int used = [self raiseWindowAtIndex:_cycle_index forApp:app];
        if (used >= 0)
          _cycle_index = used + 1; // advance for next press
        return used >= 0;
      }

      // Different app or first press — normal activate, reset cycle state.
      strncpy(_cycle_bundle_id, bundle_id, MAX_BUNDLE_ID - 1);
      _cycle_index = 1;
      [self pushHistory:bundle_id];
      _self_initiated = YES;
      return [app activateWithOptions:NSApplicationActivateAllWindows];
    }

    NSString *cached = _resolved_names[bid];
    if (cached)
      return [self activateApp:cached.UTF8String];

    NSURL *appURL = url_for_bundle_id(bid);
    if (!appURL) {
      char resolved[MAX_BUNDLE_ID];
      if (switcher_resolve_app(bundle_id, resolved, sizeof(resolved), NULL,
                               0) == APP_BY_NAME &&
          strcmp(resolved, bundle_id) != 0) {
        _resolved_names[bid] = [NSString stringWithUTF8String:resolved];
        return [self activateApp:resolved];
      }
      log_message("App not found: %s", bundle_id);
      return NO;
    }

    [self pushHistory:bundle_id];
    _self_initiated = YES;
    NSString *name = bid;
    [[NSWorkspace sharedWorkspace]
        openApplicationAtURL:appURL
               configuration:[NSWorkspaceOpenConfiguration configuration]
           completionHandler:^(NSRunningApplication *app, NSError *error) {
             if (!app)
               log_message(
                   "Failed to launch %s: %s", name.UTF8String,
                   (error ? error.localizedDescription : @"unknown error")
                       .UTF8String);
           }];
    return YES;
  }
}

- (void)clearCache {
  [_resolved_names removeAllObjects];
}

- (bool)activatePrevious {
  if (_history_count < 2)
    return NO;

  _history_count--;                                // discard current app
  const char *prev = _history[_history_count - 1]; // activate new last

  return [self activateApp:prev];
}

@end

struct Switcher {
  SwitcherImpl *impl;
};

Switcher *switcher_create(void) {
  Switcher *sw = calloc(1, sizeof(Switcher));
  sw->impl = [[SwitcherImpl alloc] init];
  return sw;
}

void switcher_destroy(Switcher *sw) {
  if (!sw)
    return;
  sw->impl = nil;
  free(sw);
}

bool switcher_activate(Switcher *sw, const char *bundle_id) {
  return [sw->impl activateApp:bundle_id];
}

void switcher_clear_cache(Switcher *sw) { [sw->impl clearCache]; }

bool switcher_activate_previous(Switcher *sw) {
  return [sw->impl activatePrevious];
}

void switcher_list_apps(bool installed, const char *filter) {
  @autoreleasepool {
    NSString *needle = filter ? [NSString stringWithUTF8String:filter] : nil;
    NSMutableDictionary<NSString *, NSString *> *rows =
        [NSMutableDictionary dictionary];

    if (installed) {
      for (NSURL *url in installed_app_urls()) {
        NSString *bid = [NSBundle bundleWithURL:url].bundleIdentifier;
        if (bid)
          rows[bid] = app_display_name(url);
      }
    } else {
      for (NSRunningApplication *app in [NSWorkspace sharedWorkspace]
               .runningApplications) {
        if (app.localizedName && app.bundleIdentifier)
          rows[app.bundleIdentifier] = app.localizedName;
      }
    }

    NSArray<NSString *> *bids = [rows keysSortedByValueUsingSelector:@selector
                                      (localizedCaseInsensitiveCompare:)];
    for (NSString *bid in bids) {
      NSString *name = rows[bid];
      if (needle &&
          [name rangeOfString:needle options:NSCaseInsensitiveSearch]
                  .location == NSNotFound &&
          [bid rangeOfString:needle options:NSCaseInsensitiveSearch].location ==
              NSNotFound)
        continue;
      printf("%-40s %s\n", name.UTF8String, bid.UTF8String);
    }
  }
}

AppResolution switcher_resolve_app(const char *name_or_id, char *bundle_id_out,
                                   size_t bundle_id_len, char *path_out,
                                   size_t path_len) {
  @autoreleasepool {
    NSString *query = [NSString stringWithUTF8String:name_or_id];
    NSURL *url = url_for_bundle_id(query);
    AppResolution kind = APP_BY_BUNDLE_ID;

    if (!url) {
      kind = APP_BY_NAME;
      for (NSURL *candidate in installed_app_urls()) {
        if ([app_display_name(candidate) caseInsensitiveCompare:query] ==
            NSOrderedSame) {
          url = candidate;
          break;
        }
      }
    }
    if (!url)
      return APP_NOT_FOUND;

    NSString *bid = [NSBundle bundleWithURL:url].bundleIdentifier;
    if (!bid)
      return APP_NOT_FOUND;
    if (bundle_id_out)
      strlcpy(bundle_id_out, bid.UTF8String, bundle_id_len);
    if (path_out)
      strlcpy(path_out, url.path.UTF8String, path_len);
    return kind;
  }
}
