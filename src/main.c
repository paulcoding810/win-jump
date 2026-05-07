#include "config.h"
#include "hotkey.h"
#include "switcher.h"
#include "ipc.h"
#include "util.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <errno.h>
#include <CoreFoundation/CoreFoundation.h>

#define WINJUMP_VERSION "0.1.0"

static Switcher *g_switcher = NULL;
static IPCServer g_ipc = {0};
static volatile sig_atomic_t g_reload = 0;
static volatile sig_atomic_t g_running = 1;

static void signal_handler(int sig) {
    if (sig == SIGHUP) g_reload = 1;
    if (sig == SIGTERM || sig == SIGINT) g_running = 0;
}

static bool hotkey_callback(char key, void *userdata) {
    Config *config = (Config *)userdata;

    if (key == config->back_key) {
        return switcher_activate_previous(g_switcher);
    }

    const char *bundle_id = config_lookup(config, key);
    if (bundle_id) {
        return switcher_activate(g_switcher, bundle_id);
    }

    return false;  // unbound key — don't consume the event
}

static Config *g_config_ptr = NULL;
static HotkeyListener *g_listener = NULL;

static void stop_daemon(void) {
    if (g_listener) {
        hotkey_stop(g_listener);
        g_listener = NULL;
    }
    CFRunLoopStop(CFRunLoopGetCurrent());
}

static void daemon_timer(CFRunLoopTimerRef timer, void *info) {
    (void)timer;
    (void)info;

    if (!g_running) {
        stop_daemon();
        return;
    }

    if (!check_accessibility_permission()) {
        log_message("Accessibility permission revoked — stopping daemon");
        stop_daemon();
        return;
    }

    if (g_reload) {
        g_reload = 0;
        config_load(get_config_path(), g_config_ptr);
        switcher_reload_config(g_switcher);
        log_message("Config reloaded");
    }

    if (g_ipc.listen_fd >= 0 && g_config_ptr) {
        ipc_server_handle(&g_ipc, g_config_ptr);
    }
}

static void daemon_run(void) {
    if (!check_accessibility_permission()) {
        fprintf(stderr, "Accessibility permission required. Run 'winjump check' to grant access.\n");
        sleep(30);
        exit(1);
    }
    
    ensure_data_dir();
    
    g_switcher = switcher_create();
    if (!g_switcher) {
        log_message("Failed to create switcher");
        exit(1);
    }
    
    Config config;
    config_load(get_config_path(), &config);
    g_config_ptr = &config;

    HotkeyListener listener;
    if (!hotkey_init(&listener, hotkey_callback, &config)) {
        log_message("Failed to init hotkey listener");
        exit(1);
    }

    if (!hotkey_start(&listener)) {
        log_message("Failed to start hotkey listener");
        exit(1);
    }
    g_listener = &listener;

    if (!ipc_server_init(&g_ipc, get_socket_path())) {
        log_message("Failed to init IPC server");
    }

    signal(SIGHUP, signal_handler);
    signal(SIGTERM, signal_handler);
    signal(SIGINT, signal_handler);

    CFRunLoopTimerContext timer_ctx = { 0, NULL, NULL, NULL, NULL };
    CFRunLoopTimerRef timer = CFRunLoopTimerCreate(
        kCFAllocatorDefault,
        CFAbsoluteTimeGetCurrent() + 0.1,
        0.1, 0, 0,
        daemon_timer,
        &timer_ctx
    );
    CFRunLoopAddTimer(CFRunLoopGetCurrent(), timer, kCFRunLoopCommonModes);

    log_message("Daemon started");
    CFRunLoopRun();

    log_message("Daemon stopping");
    CFRelease(timer);
    if (g_listener) {          // may have already been stopped by stop_daemon()
        hotkey_stop(g_listener);
        g_listener = NULL;
    }
    ipc_server_stop(&g_ipc);
    switcher_destroy(g_switcher);
    g_config_ptr = NULL;
}

static void cmd_start(void) {
    char cmd[512];
    snprintf(cmd, sizeof(cmd), "launchctl bootstrap gui/$(id -u) ~/Library/LaunchAgents/com.user.winjump.plist 2>/dev/null || launchctl load ~/Library/LaunchAgents/com.user.winjump.plist");
    system(cmd);
    printf("Daemon started\n");
}

static void cmd_stop(void) {
    char cmd[512];
    snprintf(cmd, sizeof(cmd), "launchctl bootout gui/$(id -u)/com.user.winjump 2>/dev/null || launchctl unload ~/Library/LaunchAgents/com.user.winjump.plist");
    system(cmd);
    printf("Daemon stopped\n");
}

static void cmd_reload(void) {
    char cmd[512];
    snprintf(cmd, sizeof(cmd), "launchctl kickstart -k gui/$(id -u)/com.user.winjump");
    system(cmd);
    printf("Daemon reloaded\n");
}

static void cmd_status(void) {
    IPCClient client;
    if (ipc_client_connect(&client, get_socket_path())) {
        ipc_client_send(&client, "status\n");
        char buf[8192];
        if (ipc_client_recv(&client, buf, sizeof(buf))) {
            printf("%s", buf);
        }
        ipc_client_close(&client);
    } else {
        printf("○ WinJump not running\n");
    }
}

static void cmd_install(void) {
    const char *home = getenv("HOME");
    if (!home) { fprintf(stderr, "HOME not set\n"); return; }

    char plist_path[512];
    snprintf(plist_path, sizeof(plist_path), "%s/Library/LaunchAgents/com.user.winjump.plist", home);

    FILE *f = fopen(plist_path, "w");
    if (!f) { fprintf(stderr, "Cannot write %s\n", plist_path); return; }

    fprintf(f,
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\"\n"
        "  \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
        "<plist version=\"1.0\">\n"
        "<dict>\n"
        "  <key>Label</key>\n"
        "  <string>com.user.winjump</string>\n"
        "  <key>ProgramArguments</key>\n"
        "  <array>\n"
        "    <string>/usr/local/bin/winjump</string>\n"
        "    <string>daemon</string>\n"
        "  </array>\n"
        "  <key>RunAtLoad</key>\n"
        "  <true/>\n"
        "  <key>KeepAlive</key>\n"
        "  <true/>\n"
        "  <key>ThrottleInterval</key>\n"
        "  <integer>10</integer>\n"
        "  <key>StandardOutPath</key>\n"
        "  <string>/tmp/winjump.log</string>\n"
        "  <key>StandardErrorPath</key>\n"
        "  <string>/tmp/winjump.err</string>\n"
        "</dict>\n"
        "</plist>\n"
    );
    fclose(f);
    printf("Installed to %s\n", plist_path);
}

static void cmd_uninstall(void) {
    const char *home = getenv("HOME");
    if (!home) { fprintf(stderr, "HOME not set\n"); return; }

    // Stop daemon first
    cmd_stop();

    char plist_path[512];
    snprintf(plist_path, sizeof(plist_path), "%s/Library/LaunchAgents/com.user.winjump.plist", home);
    
    if (unlink(plist_path) == 0) {
        printf("Removed %s\n", plist_path);
    } else {
        fprintf(stderr, "Failed to remove %s: %s\n", plist_path, strerror(errno));
    }
}

static void cmd_trust(void) {
    printf("Opening System Settings → Privacy & Security → Accessibility\n\n");
    printf("  1. Find 'winjump' in the list and click  −  to remove it\n");
    printf("  2. Click  +  → press Cmd+Shift+G → type /usr/local/bin/ → select winjump\n");
    printf("  3. Toggle it ON\n\n");
    printf("Then run: winjump stop && winjump start\n\n");
    printf("Note: you must repeat this after every binary update (sudo cp).\n");
    system("open 'x-apple.systempreferences:com.apple.preference.security?Privacy_Accessibility'");
}

static void cmd_apps(void) {
    switcher_list_apps();
}

static void cmd_edit(void) {
    const char *editor = getenv("EDITOR");
    if (!editor) editor = "vi";
    
    char cmd[512];
    snprintf(cmd, sizeof(cmd), "%s %s", editor, get_config_path());
    system(cmd);
}

static void cmd_check(void) {
    bool accessible = check_accessibility_permission();
    printf("Accessibility: %s\n", accessible ? "OK" : "NOT GRANTED");
    if (!accessible) request_accessibility_permission();
    printf("Config: %s\n", get_config_path());
    
    if (access(get_config_path(), F_OK) == 0) {
        printf("  exists\n");
        Config config;
        if (config_load(get_config_path(), &config)) {
            printf("  %d bindings loaded\n", config.count);
        }
    } else {
        printf("  not found\n");
    }
    
    printf("Data dir: %s\n", get_data_dir());
}

static void cmd_version(void) {
    printf("winjump %s\n", WINJUMP_VERSION);
}

int main(int argc, char **argv) {
    const char *cmd = (argc < 2) ? "daemon" : argv[1];
    
    if (strcmp(cmd, "--help") == 0 || strcmp(cmd, "help") == 0) {
        printf("WinJump - Hotkey to app launcher\n\n");
        printf("Usage: winjump [command]\n\n");
        printf("Commands:\n");
        printf("  (no args)    Run as daemon (default)\n");
        printf("  start        Start daemon via launchd\n");
        printf("  stop         Stop daemon\n");
        printf("  reload       Reload config (SIGHUP)\n");
        printf("  status       Show daemon status\n");
        printf("  install      Install launchd plist\n");
        printf("  uninstall    Remove launchd plist and stop daemon\n");
        printf("  trust        Re-grant accessibility (run after every update)\n");
        printf("  edit         Edit ~/.winjumprc\n");
        printf("  apps         List running apps and their bundle IDs\n");
        printf("  check        Check permissions and config\n");
        printf("  version      Show version\n");
        printf("  help         Show this help\n");
        return 0;
    }
    
    // Set interactive mode for non-daemon commands
    if (strcmp(cmd, "daemon") != 0) {
        hotkey_set_interactive(true);
    }
    
    if (strcmp(cmd, "daemon") == 0) {
        daemon_run();
    } else if (strcmp(cmd, "start") == 0) {
        cmd_start();
    } else if (strcmp(cmd, "stop") == 0) {
        cmd_stop();
    } else if (strcmp(cmd, "reload") == 0) {
        cmd_reload();
    } else if (strcmp(cmd, "status") == 0) {
        cmd_status();
    } else if (strcmp(cmd, "install") == 0) {
        cmd_install();
    } else if (strcmp(cmd, "uninstall") == 0) {
        cmd_uninstall();
    } else if (strcmp(cmd, "trust") == 0) {
        cmd_trust();
    } else if (strcmp(cmd, "edit") == 0) {
        cmd_edit();
    } else if (strcmp(cmd, "apps") == 0) {
        cmd_apps();
    } else if (strcmp(cmd, "check") == 0) {
        cmd_check();
    } else if (strcmp(cmd, "version") == 0) {
        cmd_version();
    } else {
        printf("Unknown command: %s\n", cmd);
        return 1;
    }
    
    return 0;
}