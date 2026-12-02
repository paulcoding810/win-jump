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
    printf("  ✗ Not set up: %s is missing. Run 'winjump start'.\n", path);
    return 1;
  }

  char prog[PATH_MAX];
  if (!plist_program(prog, sizeof(prog))) {
    printf("  ✗ Can't read the program path from %s. Run 'winjump start'.\n",
           path);
    problems++;
  } else if (access(prog, X_OK) != 0) {
    printf("  ✗ The launchd agent runs %s, which doesn't exist.\n"
           "    Run 'winjump start' with the binary you want to use.\n",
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

static int send_command(const char *command, char *out, size_t len) {
  IPCClient client;
  if (!ipc_client_connect(&client, get_socket_path()))
    return -1;
  ipc_client_send(&client, command);
  bool ok = ipc_client_recv(&client, out, len);
  ipc_client_close(&client);
  return ok ? 0 : -1;
}

// Asks the daemon for its pid and the keys it couldn't register.
static bool query_daemon(int *pid, char *failures, size_t len) {
  char buf[256];
  if (send_command("info\n", buf, sizeof(buf)) != 0)
    return false;
  *pid = 0;
  failures[0] = '\0';
  char *p = strstr(buf, "pid ");
  if (p)
    *pid = atoi(p + 4);
  p = strstr(buf, "failures ");
  if (p) {
    p += 9;
    size_t n = strcspn(p, "\n");
    if (n >= len)
      n = len - 1;
    memcpy(failures, p, n);
    failures[n] = '\0';
  }
  return true;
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

static bool current_binary(char *out, size_t len) {
  if (!get_executable_path(out, len))
    return false;
  char stable[PATH_MAX];
  if (homebrew_stable_path(out, stable, sizeof(stable)))
    strlcpy(out, stable, len);
  return true;
}

// Writes the launchd plist unless it already runs `exe`.
// Returns 1 if written, 0 if unchanged, -1 on error.
static int ensure_plist(const char *exe) {
  char prog[PATH_MAX];
  if (plist_program(prog, sizeof(prog)) && !strcmp(prog, exe))
    return 0;
  if (!ensure_data_dir()) {
    fprintf(stderr, "Can't create %s\n", get_data_dir());
    return -1;
  }

  char path[PATH_MAX];
  plist_path(path, sizeof(path));
  FILE *f = fopen(path, "w");
  if (!f) {
    fprintf(stderr, "Cannot write %s: %s\n", path, strerror(errno));
    return -1;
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
  return 1;
}

static bool bootout(void) {
  if (!service_loaded())
    return true;
  system("launchctl bootout gui/$(id -u)/" LABEL);
  for (int i = 0; i < 20 && service_loaded(); i++)
    usleep(100000);
  return !service_loaded();
}

static bool bootstrap(void) {
  char path[PATH_MAX], cmd[PATH_MAX + 64];
  plist_path(path, sizeof(path));
  snprintf(cmd, sizeof(cmd), "launchctl bootstrap gui/$(id -u) '%s'", path);
  for (int i = 0; i < 3; i++) {
    if (run_quiet(cmd) == 0 || service_loaded())
      return true;
    usleep(500000);
  }
  return system(cmd) == 0 || service_loaded();
}

static int cmd_start(void) {
  char exe[PATH_MAX];
  if (!current_binary(exe, sizeof(exe))) {
    fprintf(stderr, "Can't determine this binary's path\n");
    return 1;
  }

  char old[PATH_MAX];
  bool had_plist = plist_program(old, sizeof(old));
  int written = ensure_plist(exe);
  if (written < 0)
    return 1;
  if (written && had_plist)
    printf("Agent now runs %s (was %s)\n", exe, old);
  else if (written)
    printf("Installed launchd agent for %s\n", exe);

  if (written && !bootout()) {
    fprintf(stderr, "Couldn't unload the old agent\n");
    return 1;
  }

  if (!service_loaded()) {
    if (!bootstrap()) {
      fprintf(stderr, "launchctl bootstrap failed.\n");
      diagnose();
      return 1;
    }
  } else if (daemon_reachable()) {
    printf("● Already running\n");
    return 0;
  } else {
    run_quiet("launchctl kickstart -k gui/$(id -u)/" LABEL);
  }

  if (!wait_for_daemon(3.0)) {
    printf("○ Started, but the daemon isn't responding.\n");
    diagnose();
    return 1;
  }
  printf("● Running %s\n", exe);
  return 0;
}

static int cmd_stop(void) {
  if (!service_loaded()) {
    printf("Not running\n");
    return 0;
  }
  if (!bootout()) {
    fprintf(stderr, "launchctl bootout failed\n");
    return 1;
  }
  printf("Stopped\n");
  return 0;
}

static int cmd_restart(void) {
  if (!bootout()) {
    fprintf(stderr, "launchctl bootout failed\n");
    return 1;
  }
  return cmd_start();
}

static int cmd_uninstall(void) {
  if (!bootout()) {
    fprintf(stderr, "launchctl bootout failed\n");
    return 1;
  }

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
  printf("Then run: winjump restart\n\n");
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

// Prints the config with each binding's app lookup, hotkey conflicts and
// warnings. `daemon_failures` is the running daemon's list of keys it couldn't
// register, or NULL to test registration here. Returns the number of problems.
static int print_config(const char *daemon_failures) {
  printf("  Config   %s\n", get_config_path());
  if (access(get_config_path(), F_OK) != 0) {
    printf("  ✗ Config not found. Create it with 'winjump edit'.\n");
    return 1;
  }

  int problems = 0;
  Config config;
  config_load(get_config_path(), &config);

  char failures[MAX_BINDINGS + 2] = "";
  if (daemon_failures) {
    strlcpy(failures, daemon_failures, sizeof(failures));
  } else {
    hotkeys_register(&config, failures, sizeof(failures));
    hotkeys_unregister_all();
  }

  char mods[64];
  config_format_modifiers(config.modifiers, mods, sizeof(mods));
  printf("  Trigger  %s + key\n\n", mods);
  printf("  Bindings (%d)\n", config.count);
  for (int i = 0; i < config.count; i++) {
    Binding *b = &config.bindings[i];
    char bid[MAX_BUNDLE_ID], app_path[PATH_MAX];
    AppResolution res = switcher_resolve_app(b->bundle_id, bid, sizeof(bid),
                                             app_path, sizeof(app_path));
    bool taken = strchr(failures, b->key) != NULL;
    bool ok = res != APP_NOT_FOUND && !taken;
    problems += !ok;
    printf("    %s %c  →  %s", ok ? "✓" : "✗", b->key, b->bundle_id);
    if (res == APP_NOT_FOUND)
      printf("  (line %d: no installed app with this bundle ID or name; try "
             "'winjump apps %s')",
             b->line, b->bundle_id);
    else if (res == APP_BY_NAME)
      printf("  (bundle ID %s)", bid);
    if (taken)
      printf("  (hotkey owned by another app)");
    printf("\n");
  }
  bool back_taken = strchr(failures, config.back_key) != NULL;
  problems += back_taken;
  printf("    %s %c  →  previous app%s\n", back_taken ? "✗" : "✓",
         config.back_key, back_taken ? "  (hotkey owned by another app)" : "");

  if (config.warning_count > 0) {
    printf("\n  Warnings (%d)\n", config.warning_count);
    for (int i = 0; i < config.warning_count; i++)
      printf("    ✗ %s\n", config.warnings[i]);
    problems += config.warning_count;
  }
  return problems;
}

static int cmd_status(int argc, char **argv) {
  if (argc > 2 && !strcmp(argv[2], "--json")) {
    char buf[16384];
    if (send_command("status --json\n", buf, sizeof(buf)) == 0) {
      printf("%s", buf);
      return 0;
    }
    printf("{\"running\":false}\n");
    return 1;
  }

  int problems = 0;
  int pid;
  char failures[MAX_BINDINGS + 2];
  bool running = query_daemon(&pid, failures, sizeof(failures));
  if (running && pid == 0) {
    printf("● WinJump running an older version; run 'winjump restart'\n");
    running = false;
  } else if (running) {
    printf("● WinJump running (pid %d)\n", pid);
  } else {
    printf("○ WinJump not running\n");
    problems += diagnose();
  }
  printf("\n");
  problems += print_config(running ? failures : NULL);

  bool accessible = check_accessibility_permission();
  printf("\n  Accessibility  %s\n",
         accessible ? "granted to this terminal"
                    : "not granted (needed only for window cycling; "
                      "'winjump trust')");
  printf("  Log            %s\n", get_log_path());
  return problems ? 1 : 0;
}

static int cmd_edit(void) {
  const char *editor = getenv("EDITOR");
  if (!editor)
    editor = "vi";

  char cmd[PATH_MAX + 256];
  snprintf(cmd, sizeof(cmd), "%s '%s'", editor, get_config_path());
  if (system(cmd) != 0)
    return 1;

  int pid;
  char failures[MAX_BINDINGS + 2];
  bool running = query_daemon(&pid, failures, sizeof(failures)) && pid > 0;
  if (running) {
    usleep(400000); // let the daemon pick up the save
    query_daemon(&pid, failures, sizeof(failures));
  }
  return print_config(running ? failures : NULL) ? 1 : 0;
}

static int cmd_version(void) {
  printf("winjump %s\n", WINJUMP_VERSION);
  return 0;
}

static void print_help(void) {
  printf("WinJump - jump to apps with a hotkey\n\n");
  printf("Usage: winjump <command>\n\n");
  printf("  start            Start at login and now (sets up the launchd "
         "agent)\n");
  printf("  stop             Stop\n");
  printf("  restart          Restart, e.g. after 'brew upgrade winjump'\n");
  printf("  status [--json]  Daemon, bindings and config problems; why it "
         "isn't running\n");
  printf("  edit             Edit ~/.winjumprc (saving reloads it)\n");
  printf("  apps [-i] [name] Running apps, or installed apps by name, with "
         "bundle IDs\n");
  printf("  trust            Grant Accessibility (needed for window "
         "cycling)\n");
  printf("  uninstall        Stop and remove the launchd agent\n");
  printf("  run              Run in the foreground\n");
  printf("  version          Show version\n\n");
  printf("Pressing an app's key again cycles its windows; apps that aren't "
         "running are launched.\n");
}

static int run_foreground(void) {
  log_set_echo(isatty(STDERR_FILENO));
  signal(SIGPIPE, SIG_IGN);
  daemon_run();
  return 0;
}

int main(int argc, char **argv) {
  const char *cmd = argc < 2 ? "help" : argv[1];

  if (!strcmp(cmd, "help") || !strcmp(cmd, "--help") || !strcmp(cmd, "-h")) {
    print_help();
    return 0;
  }
  if (!strcmp(cmd, "version") || !strcmp(cmd, "--version") ||
      !strcmp(cmd, "-v"))
    return cmd_version();

  // 'daemon' is what launchd agents written by 0.2.0 run.
  if (!strcmp(cmd, "run") || !strcmp(cmd, "daemon"))
    return run_foreground();
  if (!strcmp(cmd, "start"))
    return cmd_start();
  if (!strcmp(cmd, "install")) {
    fprintf(stderr, "'winjump install' is now part of 'winjump start'.\n");
    return cmd_start();
  }
  if (!strcmp(cmd, "stop"))
    return cmd_stop();
  if (!strcmp(cmd, "restart"))
    return cmd_restart();
  if (!strcmp(cmd, "status") || !strcmp(cmd, "check"))
    return cmd_status(argc, argv);
  if (!strcmp(cmd, "edit"))
    return cmd_edit();
  if (!strcmp(cmd, "apps"))
    return cmd_apps(argc, argv);
  if (!strcmp(cmd, "trust"))
    return cmd_trust();
  if (!strcmp(cmd, "uninstall"))
    return cmd_uninstall();

  fprintf(stderr, "Unknown command: %s (see 'winjump help')\n", cmd);
  return 1;
}
