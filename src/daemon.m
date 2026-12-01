#import "daemon.h"
#include "config.h"
#include "hotkey.h"
#include "ipc.h"
#include "switcher.h"
#include "util.h"
#import <Carbon/Carbon.h>
#import <Cocoa/Cocoa.h>
#include <fcntl.h>
#include <signal.h>

static Config g_config;
static Switcher *g_switcher;
static IPCServer g_ipc = {.listen_fd = -1};
static char g_hotkey_failures[MAX_BINDINGS + 2];
static dispatch_source_t g_config_watch;

static void on_hotkey(char key, void *userdata) {
  (void)userdata;
  if (key == g_config.back_key) {
    switcher_activate_previous(g_switcher);
    return;
  }
  const char *app = config_lookup(&g_config, key);
  if (app)
    switcher_activate(g_switcher, app);
}

static void register_hotkeys(void) {
  hotkeys_register(&g_config, g_hotkey_failures, sizeof(g_hotkey_failures));
}

static void reload(void) {
  config_load(get_config_path(), &g_config);
  log_set_verbose(g_config.debug);
  switcher_clear_cache(g_switcher);
  register_hotkeys();
}

// Editors save atomically (write temp file, rename over), which invalidates
// the watched vnode, so every event re-arms the watch on the new file.
static void watch_config(void) {
  int fd = open(get_config_path(), O_EVTONLY);
  if (fd < 0) {
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 2 * NSEC_PER_SEC),
                   dispatch_get_main_queue(), ^{
                     if (access(get_config_path(), F_OK) == 0)
                       reload();
                     watch_config();
                   });
    return;
  }

  g_config_watch =
      dispatch_source_create(DISPATCH_SOURCE_TYPE_VNODE, (uintptr_t)fd,
                             DISPATCH_VNODE_WRITE | DISPATCH_VNODE_EXTEND |
                                 DISPATCH_VNODE_DELETE | DISPATCH_VNODE_RENAME,
                             dispatch_get_main_queue());
  dispatch_source_set_event_handler(g_config_watch, ^{
    dispatch_source_cancel(g_config_watch);
    g_config_watch = nil;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 150 * NSEC_PER_MSEC),
                   dispatch_get_main_queue(), ^{
                     log_message("Config changed, reloading");
                     reload();
                     watch_config();
                   });
  });
  dispatch_source_set_cancel_handler(g_config_watch, ^{
    close(fd);
  });
  dispatch_resume(g_config_watch);
}

static dispatch_source_t g_ipc_source;
static dispatch_source_t g_signal_sources[3];

static void shutdown_daemon(int sig) {
  log_message("Daemon stopping (signal %d)", sig);
  hotkeys_unregister_all();
  ipc_server_stop(&g_ipc);
  switcher_destroy(g_switcher);
  exit(0);
}

static void watch_signals(void) {
  const int sigs[3] = {SIGHUP, SIGTERM, SIGINT};
  for (int i = 0; i < 3; i++) {
    int sig = sigs[i];
    signal(sig, SIG_IGN);
    g_signal_sources[i] =
        dispatch_source_create(DISPATCH_SOURCE_TYPE_SIGNAL, (uintptr_t)sig, 0,
                               dispatch_get_main_queue());
    dispatch_source_set_event_handler(g_signal_sources[i], ^{
      if (sig == SIGHUP) {
        log_message("SIGHUP, reloading");
        reload();
      } else {
        shutdown_daemon(sig);
      }
    });
    dispatch_resume(g_signal_sources[i]);
  }
}

static void serve_ipc(void) {
  if (!ensure_data_dir() || !ipc_server_init(&g_ipc, get_socket_path())) {
    log_message("IPC unavailable; status/reload won't reach the daemon");
    return;
  }
  static IPCContext ctx;
  ctx = (IPCContext){&g_config, reload, g_hotkey_failures};
  g_ipc_source = dispatch_source_create(DISPATCH_SOURCE_TYPE_READ,
                                        (uintptr_t)g_ipc.listen_fd, 0,
                                        dispatch_get_main_queue());
  dispatch_source_set_event_handler(g_ipc_source, ^{
    while (ipc_server_handle(&g_ipc, &ctx))
      ;
  });
  dispatch_resume(g_ipc_source);
}

void daemon_run(void) {
  @autoreleasepool {
    ensure_data_dir();
    [NSApplication sharedApplication];
    [NSApp setActivationPolicy:NSApplicationActivationPolicyProhibited];

    g_switcher = switcher_create();
    config_load(get_config_path(), &g_config);
    log_set_verbose(g_config.debug);

    if (!hotkeys_install(on_hotkey, NULL)) {
      log_message("Failed to install the hotkey handler");
      exit(1);
    }
    register_hotkeys();

    [[NSDistributedNotificationCenter defaultCenter]
        addObserverForName:(__bridge NSString *)
                               kTISNotifySelectedKeyboardInputSourceChanged
                    object:nil
                     queue:[NSOperationQueue mainQueue]
                usingBlock:^(NSNotification *note) {
                  (void)note;
                  log_message("Keyboard layout changed, re-registering");
                  register_hotkeys();
                }];

    serve_ipc();
    watch_signals();
    watch_config();

    if (!check_accessibility_permission())
      log_message("Accessibility not granted: hotkeys work, but window "
                  "cycling needs it ('winjump trust')");

    log_message("Daemon started (pid %d)", getpid());
    [NSApp run];
  }
}
