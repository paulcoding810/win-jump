#include "util.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <errno.h>
#include <limits.h>
#include <sys/stat.h>
#include <Carbon/Carbon.h>

static char config_path[PATH_MAX];
static char socket_path[PATH_MAX];
static char log_path[PATH_MAX];
static char data_dir[PATH_MAX];
static bool paths_initialized = false;

static void init_paths(void) {
    if (paths_initialized) return;
    
    const char *home = getenv("HOME");
    if (!home) home = "/tmp";
    
    snprintf(data_dir, PATH_MAX, "%s/Library/Application Support/winjump", home);
    snprintf(config_path, PATH_MAX, "%s/.winjumprc", home);
    snprintf(socket_path, PATH_MAX, "%s/winjump.sock", data_dir);
    snprintf(log_path, PATH_MAX, "%s/winjump.log", data_dir);
    
    paths_initialized = true;
}

char *get_config_path(void) { init_paths(); return config_path; }
char *get_socket_path(void) { init_paths(); return socket_path; }
char *get_log_path(void) { init_paths(); return log_path; }
char *get_data_dir(void) { init_paths(); return data_dir; }

bool ensure_data_dir(void) {
    init_paths();
    int ret = mkdir(data_dir, 0755);
    return ret == 0 || errno == EEXIST;
}

void log_message(const char *fmt, ...) {
    FILE *f = fopen(get_log_path(), "a");
    if (!f) return;
    
    va_list args;
    va_start(args, fmt);
    vfprintf(f, fmt, args);
    va_end(args);
    fputc('\n', f);
    fclose(f);
}

bool check_accessibility_permission(void) {
    return AXIsProcessTrusted();
}

bool request_accessibility_permission(void) {
    CFStringRef keys[] = { kAXTrustedCheckOptionPrompt };
    CFBooleanRef values[] = { kCFBooleanTrue };
    CFDictionaryRef options = CFDictionaryCreate(
        kCFAllocatorDefault,
        (const void **)keys,
        (const void **)values,
        1,
        &kCFTypeDictionaryKeyCallBacks,
        &kCFTypeDictionaryValueCallBacks
    );
    bool trusted = AXIsProcessTrustedWithOptions(options);
    CFRelease(options);
    return trusted;
}
