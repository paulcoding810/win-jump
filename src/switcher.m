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
    
    [self pushHistory:[bundleId UTF8String]];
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

- (bool)raiseNextWindow:(NSRunningApplication *)app {
    AXUIElementRef axApp = AXUIElementCreateApplication(app.processIdentifier);
    CFArrayRef windows = NULL;
    AXUIElementCopyAttributeValue(axApp, kAXWindowsAttribute, (CFTypeRef *)&windows);

    bool raised = false;
    if (windows) {
        CFIndex count = CFArrayGetCount(windows);
        if (count > 1) {
            // windows are Z-ordered front-to-back; index 1 is the next one back
            AXUIElementRef next = (AXUIElementRef)CFArrayGetValueAtIndex(windows, 1);
            raised = (AXUIElementPerformAction(next, kAXRaiseAction) == kAXErrorSuccess);
        }
        CFRelease(windows);
    }
    CFRelease(axApp);
    return raised;
}

- (bool)activateApp:(const char *)bundle_id {
    @autoreleasepool {
        NSString *bid = [NSString stringWithUTF8String:bundle_id];

        NSArray *apps = [NSRunningApplication runningApplicationsWithBundleIdentifier:bid];

        if (apps.count > 0) {
            NSRunningApplication *app = apps.firstObject;

            // Already frontmost — raise the next window instead of re-activating
            if (app.active) {
                return [self raiseNextWindow:app];
            }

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
