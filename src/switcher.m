#import "switcher.h"
#import <Cocoa/Cocoa.h>
#import <ApplicationServices/ApplicationServices.h>
#include "config.h"
#include "util.h"
#include <stdlib.h>
#include <string.h>

#define MAX_HISTORY 50

@interface SwitcherImpl : NSObject {
    Config _config;
    char _history[MAX_HISTORY][MAX_BUNDLE_ID];
    int _history_count;
    BOOL _self_initiated;
    // window cycling state
    char _cycle_bundle_id[MAX_BUNDLE_ID];
    int  _cycle_index;   // index of the window to raise on next cycle press
}
- (void)setConfig:(Config *)config;
- (bool)activateApp:(const char *)bundle_id;
- (bool)activatePrevious;
- (void)reloadConfig;
@end

@implementation SwitcherImpl

- (instancetype)init {
    self = [super init];
    if (self) {
        _history_count = 0;
        _self_initiated = NO;
        _cycle_bundle_id[0] = '\0';
        _cycle_index = 1;
        config_default(&_config);
        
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
    if (!app) return;

    NSString *bundleId = app.bundleIdentifier;
    if (!bundleId) return;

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

- (void)setConfig:(Config *)config {
    if (config) memcpy(&_config, config, sizeof(Config));
}

// Raises windows[index] and switches to its Space (handles fullscreen).
// Wraps index into [1, count-1]. Returns index used, or -1 if only one window.
- (int)raiseWindowAtIndex:(int)index forApp:(NSRunningApplication *)app {
    AXUIElementRef axApp = AXUIElementCreateApplication(app.processIdentifier);
    CFArrayRef windows = NULL;
    AXUIElementCopyAttributeValue(axApp, kAXWindowsAttribute, (CFTypeRef *)&windows);

    int used = -1;
    if (windows) {
        CFIndex count = CFArrayGetCount(windows);
        if (count > 1) {
            int idx = ((index - 1) % (int)(count - 1)) + 1;  // wrap into [1, count-1]
            AXUIElementRef win = (AXUIElementRef)CFArrayGetValueAtIndex(windows, idx);
            // Set the target window as focused so macOS knows which Space to switch to.
            // kAXRaiseAction alone only reorders within the current Space.
            AXUIElementSetAttributeValue(win, kAXMainAttribute, kCFBooleanTrue);
            AXUIElementSetAttributeValue(axApp, kAXFocusedWindowAttribute, win);
            [app activateWithOptions:NSApplicationActivateIgnoringOtherApps];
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

        NSArray *apps = [NSRunningApplication runningApplicationsWithBundleIdentifier:bid];

        if (apps.count > 0) {
            NSRunningApplication *app = apps.firstObject;

            if (app.active && strcmp(bundle_id, _cycle_bundle_id) == 0) {
                // Same app pressed again while already frontmost — cycle to next window.
                int used = [self raiseWindowAtIndex:_cycle_index forApp:app];
                if (used >= 0) _cycle_index = used + 1;  // advance for next press
                return used >= 0;
            }

            // Different app or first press — normal activate, reset cycle state.
            strncpy(_cycle_bundle_id, bundle_id, MAX_BUNDLE_ID - 1);
            _cycle_index = 1;
            [self pushHistory:bundle_id];
            _self_initiated = YES;
            return [app activateWithOptions:NSApplicationActivateAllWindows];
        }
        
        CFArrayRef urls = LSCopyApplicationURLsForBundleIdentifier((__bridge CFStringRef)bid, NULL);
        NSURL *appURL = nil;
        
        if (urls && CFArrayGetCount(urls) > 0) {
            appURL = (__bridge NSURL *)CFArrayGetValueAtIndex(urls, 0);
        }
        
        if (urls) CFRelease(urls);
        
        if (!appURL) {
            log_message("App not found for bundle ID: %s", bundle_id);
            return NO;
        }
        
        NSError *error = nil;
        NSRunningApplication *newApp = [[NSWorkspace sharedWorkspace]
            launchApplicationAtURL:appURL
            options:NSWorkspaceLaunchDefault
            configuration:@{}
            error:&error];
        
        if (newApp) {
            [self pushHistory:bundle_id];
            _self_initiated = YES;
            return YES;
        }
        
        log_message("Failed to launch app: %s", error.localizedDescription.UTF8String);
        return NO;
    }
}

- (bool)activatePrevious {
    if (_history_count < 2) return NO;

    _history_count--;                              // discard current app
    const char *prev = _history[_history_count - 1]; // activate new last

    return [self activateApp:prev];
}

- (void)reloadConfig {
    config_load(get_config_path(), &_config);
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
    if (!sw) return;
    sw->impl = nil;
    free(sw);
}

bool switcher_activate(Switcher *sw, const char *bundle_id) {
    return [sw->impl activateApp:bundle_id];
}

bool switcher_activate_previous(Switcher *sw) {
    return [sw->impl activatePrevious];
}

void switcher_reload_config(Switcher *sw) {
    [sw->impl reloadConfig];
}

void switcher_list_apps(void) {
    @autoreleasepool {
        NSArray<NSRunningApplication *> *apps =
            [[NSWorkspace sharedWorkspace].runningApplications
                sortedArrayUsingDescriptors:@[
                    [NSSortDescriptor sortDescriptorWithKey:@"localizedName"
                                                 ascending:YES]
                ]];
        for (NSRunningApplication *app in apps) {
            NSString *name = app.localizedName;
            NSString *bid  = app.bundleIdentifier;
            if (name && bid)
                printf("%-40s %s\n", name.UTF8String, bid.UTF8String);
        }
    }
}
