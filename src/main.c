#include "config.h"
#include "daemon.h"
#include "hotkey.h"
#include "ipc.h"
#include "switcher.h"
#include "util.h"
#include <CoreFoundation/CoreFoundation.h>
#include <errno.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#ifndef WINJUMP_VERSION
#define WINJUMP_VERSION "0.1.0"
#endif

#define LABEL "com.user.winjump"

static void plist_path(char *out, size_t len) {
  const char *home = getenv("HOME");
  snprintf(out, len, "%s/Library/LaunchAgents/" LABEL ".plist",
           home ? home : "");
}

static int run_quiet(const char *cmd) {
  char full[1024];
  snprintf(full, sizeof(full), "%s >/dev/null 2>&1", cmd);
  int rc = system(full);
  return (rc == -1 || !WIFEXITED(rc)) ? -1 : WEXITSTATUS(rc);
}

static bool service_loaded(void) {
  return run_quiet("launchctl print gui/$(id -u)/" LABEL) == 0;
}

static bool plist_program(char *out, size_t len) {
  char path[PATH_MAX];
  plist_path(path, sizeof(path));
  CFURLRef url = CFURLCreateFromFileSystemRepresentation(
      NULL, (const UInt8 *)path, (CFIndex)strlen(path), false);
  CFReadStreamRef stream = url ? CFReadStreamCreateWithFile(NULL, url) : NULL;
  bool ok = false;
  if (stream && CFReadStreamOpen(stream)) {
    CFPropertyListRef plist = CFPropertyListCreateWithStream(
        NULL, stream, 0, kCFPropertyListImmutable, NULL, NULL);
    if (plist && CFGetTypeID(plist) == CFDictionaryGetTypeID()) {
      CFArrayRef args = CFDictionaryGetValue(plist, CFSTR("ProgramArguments"));
      if (args && CFGetTypeID(args) == CFArrayGetTypeID() &&
          CFArrayGetCount(args) > 0) {
        CFStringRef prog = CFArrayGetValueAtIndex(args, 0);
        ok = CFGetTypeID(prog) == CFStringGetTypeID() &&
             CFStringGetFileSystemRepresentation(prog, out, (CFIndex)len);
      }
    }
    if (plist)
      CFRelease(plist);
    CFReadStreamClose(stream);
  }
  if (stream)
    CFRelease(stream);
  if (url)
    CFRelease(url);
  return ok;
}

static bool daemon_reachable(void) {
  IPCClient client;
  if (!ipc_client_connect(&client, get_socket_path()))
    return false;
  ipc_client_close(&client);
  return true;
}

static void print_recent_errors(void) {
  FILE *f = fopen(get_log_path(), "r");
  if (!f)
    return;
  fseek(f, 0, SEEK_END);
  long size = ftell(f);
  fseek(f, size > 16384 ? size - 16384 : 0, SEEK_SET);

  char lines[3][512] = {{0}};
  int found = 0;
  char line[512];
  while (fgets(line, sizeof(line), f)) {
    if (strstr(line, "Failed") || strstr(line, "permission") ||
        strstr(line, "revoked") || strstr(line, "not found")) {
      strncpy(lines[found % 3], line, sizeof(lines[0]) - 1);
      found++;
    }
  }
  fclose(f);
  if (!found)
    return;
  printf("\n  Recent errors (%s):\n", get_log_path());
  int n = found < 3 ? found : 3;
  for (int i = found - n; i < found; i++)
    printf("    %s", lines[i % 3]);
}

// Explains why the daemon isn't reachable. Returns the number of problems.
static int diagnose(void) {
  int problems = 0;
  char path[PATH_MAX];
  plist_path(path, sizeof(path));

  if (access(path, F_OK) != 0) {
    printf("  ✗ Not installed: %s is missing. Run 'winjump install'.\n", path);
    return 1;
  }

  char prog[PATH_MAX];
  if (!plist_program(prog, sizeof(prog))) {
    printf("  ✗ Can't read the program path from %s. Run 'winjump install'.\n",
           path);
    problems++;
  } else if (access(prog, X_OK) != 0) {
    printf("  ✗ The launchd agent runs %s, which doesn't exist.\n"
           "    Run 'winjump install' with the binary you want to use, then "
           "'winjump start'.\n",
           prog);
    problems++;
  }

  if (!service_loaded()) {
    printf("  ✗ The launchd agent isn't loaded. Run 'winjump start'.\n");
    problems++;
  } else if (!problems) {
    printf("  ✗ The launchd agent is loaded but the daemon isn't responding.\n"
           "    It is probably failing at startup; see the errors below and\n"
           "    %s/launchd.log.\n",
           get_data_dir());
    problems++;
  }

  print_recent_errors();
  return problems;
}

static bool wait_for_daemon(double seconds) {
  for (int i = 0; i < (int)(seconds * 10); i++) {
    if (daemon_reachable())
      return true;
    usleep(100000);
  }
  return false;
}

static int cmd_start(void) {
  char path[PATH_MAX];
  plist_path(path, sizeof(path));
  if (access(path, F_OK) != 0) {
    fprintf(stderr, "Not installed: %s is missing. Run 'winjump install'.\n",
            path);
    return 1;
  }

  if (!service_loaded()) {
    char cmd[PATH_MAX + 64];
    snprintf(cmd, sizeof(cmd), "launchctl bootstrap gui/$(id -u) '%s'", path);
    int rc = system(cmd);
    if (rc != 0 && !service_loaded()) {
      fprintf(stderr, "launchctl bootstrap failed.\n");
      diagnose();
      return 1;
    }
  }

  if (!wait_for_daemon(3.0)) {
    printf("○ The daemon was started but isn't responding.\n");
    diagnose();
    return 1;
  }
  printf("● Daemon running\n");
  return 0;
}

static int cmd_stop(void) {
  if (!service_loaded()) {
    printf("Daemon isn't loaded\n");
    return 0;
  }
  int rc = system("launchctl bootout gui/$(id -u)/" LABEL);
  if (rc != 0 && service_loaded()) {
    fprintf(stderr, "launchctl bootout failed\n");
    return 1;
  }
  printf("Daemon stopped\n");
  return 0;
}

static int send_command(const char *command) {
  IPCClient client;
  if (!ipc_client_connect(&client, get_socket_path()))
    return -1;
  ipc_client_send(&client, command);
  char buf[16384];
  bool ok = ipc_client_recv(&client, buf, sizeof(buf));
  ipc_client_close(&client);
  if (!ok)
    return -1;
  printf("%s", buf);
  return 0;
}

static int cmd_reload(void) {
  if (send_command("reload\n") == 0)
    return 0;
  printf("○ WinJump not running, nothing to reload.\n");
  diagnose();
  return 1;
}

static int cmd_status(int argc, char **argv) {
  bool json = argc > 2 && !strcmp(argv[2], "--json");
  if (send_command(json ? "status --json\n" : "status\n") == 0)
    return 0;
  if (json) {
    printf("{\"running\":false}\n");
    return 1;
  }
  printf("○ WinJump not running\n");
  diagnose();
  return 1;
}

static void xml_escape(const char *in, char *out, size_t len) {
  size_t o = 0;
  for (; *in && o + 7 < len; in++) {
    const char *rep = NULL;
    if (*in == '&')
      rep = "&amp;";
    else if (*in == '<')
      rep = "&lt;";
    else if (*in == '>')
      rep = "&gt;";
    if (rep) {
      size_t n = strlen(rep);
      memcpy(out + o, rep, n);
      o += n;
    } else {
      out[o++] = *in;
    }
  }
  out[o] = '\0';
}

// Homebrew installs into a versioned Cellar directory that 'brew upgrade'
// deletes; returns the stable <prefix>/opt/winjump path instead.
static bool homebrew_stable_path(const char *exe, char *out, size_t len) {
  const char *cellar = strstr(exe, "/Cellar/winjump/");
  if (!cellar)
    return false;
  const char *bin = strstr(cellar, "/bin/");
  if (!bin)
    return false;
  snprintf(out, len, "%.*s/opt/winjump%s", (int)(cellar - exe), exe, bin);
  return access(out, X_OK) == 0;
}

static bool installed_by_homebrew(void) {
  char exe[PATH_MAX];
  return get_executable_path(exe, sizeof(exe)) &&
         strstr(exe, "/Cellar/winjump/") != NULL;
}

static int cmd_install(void) {
  char exe[PATH_MAX];
  if (!get_executable_path(exe, sizeof(exe))) {
    fprintf(stderr, "Can't determine this binary's path\n");
    return 1;
  }
  char stable[PATH_MAX];
  if (homebrew_stable_path(exe, stable, sizeof(stable)))
    strcpy(exe, stable);
  if (!ensure_data_dir()) {
    fprintf(stderr, "Can't create %s\n", get_data_dir());
    return 1;
  }

  char path[PATH_MAX];
  plist_path(path, sizeof(path));
  FILE *f = fopen(path, "w");
  if (!f) {
    fprintf(stderr, "Cannot write %s: %s\n", path, strerror(errno));
    return 1;
  }

  char exe_xml[PATH_MAX * 2], dir_xml[PATH_MAX * 2];
  xml_escape(exe, exe_xml, sizeof(exe_xml));
  xml_escape(get_data_dir(), dir_xml, sizeof(dir_xml));

  fprintf(f,
          "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
          "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\"\n"
          "  \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
          "<plist version=\"1.0\">\n"
          "<dict>\n"
          "  <key>Label</key>\n"
          "  <string>" LABEL "</string>\n"
          "  <key>ProgramArguments</key>\n"
          "  <array>\n"
          "    <string>%s</string>\n"
          "    <string>daemon</string>\n"
          "  </array>\n"
          "  <key>RunAtLoad</key>\n"
          "  <true/>\n"
          "  <key>KeepAlive</key>\n"
          "  <true/>\n"
          "  <key>ThrottleInterval</key>\n"
          "  <integer>10</integer>\n"
          "  <key>StandardOutPath</key>\n"
          "  <string>%s/launchd.log</string>\n"
          "  <key>StandardErrorPath</key>\n"
          "  <string>%s/launchd.log</string>\n"
          "</dict>\n"
          "</plist>\n",
          exe_xml, dir_xml, dir_xml);
  fclose(f);
  printf("Installed %s\n  runs: %s daemon\n", path, exe);
  if (service_loaded())
    printf("The agent is already loaded; run 'winjump stop && winjump start' "
           "to use the new binary.\n");
  else
    printf("Next: 'winjump trust' (once per binary), then 'winjump start'.\n");
  return 0;
}

static int cmd_uninstall(void) {
  cmd_stop();

  char path[PATH_MAX];
  plist_path(path, sizeof(path));
  if (unlink(path) == 0) {
    printf("Removed %s\n", path);
    return 0;
  }
  fprintf(stderr, "Failed to remove %s: %s\n", path, strerror(errno));
  return 1;
}

static int cmd_trust(void) {
  char prog[PATH_MAX];
  if (!plist_program(prog, sizeof(prog)) &&
      !get_executable_path(prog, sizeof(prog)))
    strcpy(prog, "winjump");

  char dir[PATH_MAX];
  strncpy(dir, prog, sizeof(dir) - 1);
  dir[sizeof(dir) - 1] = '\0';
  char *slash = strrchr(dir, '/');
  if (slash)
    slash[1] = '\0';

  printf("Accessibility is needed only for cycling an app's windows; hotkeys "
         "work without it.\n\n");
  printf("Opening System Settings → Privacy & Security → Accessibility\n\n");
  printf("  1. Find 'winjump' in the list and click  −  to remove it\n");
  printf("  2. Click  +  → press Cmd+Shift+G → type %s → select winjump\n",
         dir);
  printf("  3. Toggle it ON\n\n");
  printf("Then run: winjump stop && winjump start\n\n");
  if (installed_by_homebrew())
    printf("Note: repeat this after every 'brew upgrade winjump'.\n");
  else
    printf("Note: unless builds are signed with a stable certificate (see "
           "README), repeat this after every update of %s.\n",
           prog);
  system("open "
         "'x-apple.systempreferences:com.apple.preference.security?Privacy_"
         "Accessibility'");
  return 0;
}

static int cmd_apps(int argc, char **argv) {
  bool installed = false;
  const char *filter = NULL;
  for (int i = 2; i < argc; i++) {
    if (!strcmp(argv[i], "--installed") || !strcmp(argv[i], "-i"))
      installed = true;
    else if (argv[i][0] == '-') {
      fprintf(stderr,
              "Unknown option: %s\nUsage: winjump apps [--installed] "
              "[name]\n",
              argv[i]);
      return 1;
    } else
      filter = argv[i];
  }
  switcher_list_apps(installed || filter != NULL, filter);
  return 0;
}

static int cmd_edit(void) {
  const char *editor = getenv("EDITOR");
  if (!editor)
    editor = "vi";

  char cmd[PATH_MAX + 256];
  snprintf(cmd, sizeof(cmd), "%s '%s'", editor, get_config_path());
  int rc = system(cmd);
  if (rc == 0 && daemon_reachable()) {
    printf("Reloading config...\n");
    return send_command("reload\n") == 0 ? 0 : 1;
  }
  return rc == 0 ? 0 : 1;
}

static int cmd_check(void) {
  int problems = 0;

  bool accessible = check_accessibility_permission();
  printf("Accessibility (this terminal): %s\n",
         accessible ? "OK" : "not granted (only needed for window cycling)");

  printf("\nConfig: %s\n", get_config_path());
  if (access(get_config_path(), F_OK) != 0) {
    printf("  ✗ not found. Create it with 'winjump edit'.\n");
    problems++;
  } else {
    Config config;
    config_load(get_config_path(), &config);

    char mods[64];
    config_format_modifiers(config.modifiers, mods, sizeof(mods));
    printf("  Trigger: %s + key\n", mods);
    printf("  Bindings (%d):\n", config.count);
    for (int i = 0; i < config.count; i++) {
      Binding *b = &config.bindings[i];
      char bid[MAX_BUNDLE_ID], app_path[PATH_MAX];
      switch (switcher_resolve_app(b->bundle_id, bid, sizeof(bid), app_path,
                                   sizeof(app_path))) {
      case APP_BY_BUNDLE_ID:
        printf("    ✓ %c  →  %s  (%s)\n", b->key, b->bundle_id, app_path);
        break;
      case APP_BY_NAME:
        printf("    ✓ %c  →  %s  (app name; bundle ID %s)\n", b->key,
               b->bundle_id, bid);
        break;
      case APP_NOT_FOUND:
        printf("    ✗ %c  →  %s  (line %d: no installed app with this bundle "
               "ID or name; try 'winjump apps %s')\n",
               b->key, b->bundle_id, b->line, b->bundle_id);
        problems++;
        break;
      }
    }
    printf("    ✓ %c  →  previous app\n", config.back_key);

    if (!daemon_reachable()) {
      char failed[MAX_BINDINGS + 2];
      if (hotkeys_register(&config, failed, sizeof(failed)) > 0) {
        printf("  ✗ Can't register hotkeys for: %s (another app may own the "
               "chord)\n",
               failed);
        problems++;
      }
      hotkeys_unregister_all();
    }

    if (config.warning_count > 0) {
      printf("  Warnings (%d):\n", config.warning_count);
      for (int i = 0; i < config.warning_count; i++)
        printf("    ✗ %s\n", config.warnings[i]);
      problems += config.warning_count;
    }
  }

  printf("\nDaemon:\n");
  if (daemon_reachable()) {
    printf("  ✓ running\n");
  } else {
    problems += diagnose();
  }

  printf("\nLog: %s\n", get_log_path());
  printf("\n%s\n", problems ? "Problems found." : "All good.");
  return problems ? 1 : 0;
}

static int cmd_version(void) {
  printf("winjump %s\n", WINJUMP_VERSION);
  return 0;
}

static void print_help(void) {
  printf("WinJump - jump to apps with a hotkey\n\n");
  printf("Usage: winjump [command]\n\n");
  printf("Commands:\n");
  printf("  daemon       Run the daemon in the foreground (default with no "
         "args)\n");
  printf("  install      Install the launchd agent for this binary\n");
  printf("  start        Start the daemon via launchd\n");
  printf("  stop         Stop the daemon\n");
  printf("  reload       Reload ~/.winjumprc now (saving it also reloads)\n");
  printf("  status [--json]\n");
  printf("               Show bindings, or why the daemon isn't running\n");
  printf("  uninstall    Stop the daemon and remove the launchd agent\n");
  printf("  trust        Grant Accessibility (needed for window cycling)\n");
  printf("  edit         Edit ~/.winjumprc\n");
  printf("  apps [-i] [name]\n");
  printf("               List running apps; -i/--installed or a name searches "
         "installed apps\n");
  printf("  check        Check permissions, config and daemon\n");
  printf("  version      Show version\n");
  printf("  help         Show this help\n\n");
  printf("Pressing an app's key again cycles its windows; apps that aren't "
         "running are launched.\nThe config reloads automatically when "
         "saved.\n");
  printf("Log: %s\n", get_log_path());
}

int main(int argc, char **argv) {
  const char *cmd = (argc < 2) ? "daemon" : argv[1];

  if (!strcmp(cmd, "help") || !strcmp(cmd, "--help") || !strcmp(cmd, "-h")) {
    print_help();
    return 0;
  }
  if (!strcmp(cmd, "--version") || !strcmp(cmd, "-v"))
    return cmd_version();

  if (!strcmp(cmd, "daemon")) {
    log_set_echo(isatty(STDERR_FILENO));
    signal(SIGPIPE, SIG_IGN);
    daemon_run();
    return 0;
  }
  if (!strcmp(cmd, "start"))
    return cmd_start();
  if (!strcmp(cmd, "stop"))
    return cmd_stop();
  if (!strcmp(cmd, "reload"))
    return cmd_reload();
  if (!strcmp(cmd, "status"))
    return cmd_status(argc, argv);
  if (!strcmp(cmd, "install"))
    return cmd_install();
  if (!strcmp(cmd, "uninstall"))
    return cmd_uninstall();
  if (!strcmp(cmd, "trust"))
    return cmd_trust();
  if (!strcmp(cmd, "edit"))
    return cmd_edit();
  if (!strcmp(cmd, "apps"))
    return cmd_apps(argc, argv);
  if (!strcmp(cmd, "check"))
    return cmd_check();
  if (!strcmp(cmd, "version"))
    return cmd_version();

  fprintf(stderr, "Unknown command: %s (see 'winjump help')\n", cmd);
  return 1;
}
