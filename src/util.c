#include "util.h"
#include <Carbon/Carbon.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <mach-o/dyld.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

static char config_path[PATH_MAX];
static char socket_path[PATH_MAX];
static char log_path[PATH_MAX];
static char data_dir[PATH_MAX];
static bool paths_initialized = false;

static void init_paths(void) {
  if (paths_initialized)
    return;

  const char *home = getenv("HOME");
  if (!home)
    home = "/tmp";

  snprintf(data_dir, PATH_MAX, "%s/Library/Application Support/winjump", home);
  snprintf(config_path, PATH_MAX, "%s/.winjumprc", home);
  snprintf(socket_path, PATH_MAX, "%s/winjump.sock", data_dir);
  snprintf(log_path, PATH_MAX, "%s/winjump.log", data_dir);

  paths_initialized = true;
}

char *get_config_path(void) {
  init_paths();
  return config_path;
}
char *get_socket_path(void) {
  init_paths();
  return socket_path;
}
char *get_log_path(void) {
  init_paths();
  return log_path;
}
char *get_data_dir(void) {
  init_paths();
  return data_dir;
}

bool ensure_data_dir(void) {
  init_paths();
  char tmp[PATH_MAX];
  strncpy(tmp, data_dir, sizeof(tmp) - 1);
  tmp[sizeof(tmp) - 1] = '\0';
  for (char *p = tmp + 1; *p; p++) {
    if (*p != '/')
      continue;
    *p = '\0';
    if (mkdir(tmp, 0755) != 0 && errno != EEXIST)
      return false;
    *p = '/';
  }
  return mkdir(tmp, 0700) == 0 || errno == EEXIST;
}

static bool log_echo = false;
static bool log_verbose = false;

void log_set_echo(bool echo) { log_echo = echo; }
void log_set_verbose(bool verbose) { log_verbose = verbose; }

static void rotate_log_if_needed(int fd) {
  struct stat st;
  if (fstat(fd, &st) != 0 || st.st_size < LOG_MAX_BYTES)
    return;
  char old[PATH_MAX];
  snprintf(old, sizeof(old), "%s.1", get_log_path());
  rename(get_log_path(), old);
}

static void log_write(const char *fmt, va_list args) {
  if (log_echo) {
    va_list copy;
    va_copy(copy, args);
    vfprintf(stderr, fmt, copy);
    fputc('\n', stderr);
    va_end(copy);
  }

  int fd = open(get_log_path(), O_WRONLY | O_APPEND | O_CREAT, 0600);
  if (fd < 0 && errno == ENOENT && ensure_data_dir())
    fd = open(get_log_path(), O_WRONLY | O_APPEND | O_CREAT, 0600);
  if (fd < 0)
    return;
  fchmod(fd, 0600);
  rotate_log_if_needed(fd);

  FILE *f = fdopen(fd, "a");
  if (!f) {
    close(fd);
    return;
  }

  time_t now = time(NULL);
  struct tm tm;
  localtime_r(&now, &tm);
  char stamp[32];
  strftime(stamp, sizeof(stamp), "%Y-%m-%d %H:%M:%S", &tm);
  fprintf(f, "%s ", stamp);
  vfprintf(f, fmt, args);
  fputc('\n', f);
  fclose(f);
}

void log_message(const char *fmt, ...) {
  va_list args;
  va_start(args, fmt);
  log_write(fmt, args);
  va_end(args);
}

void log_debug(const char *fmt, ...) {
  if (!log_verbose)
    return;
  va_list args;
  va_start(args, fmt);
  log_write(fmt, args);
  va_end(args);
}

bool get_executable_path(char *out, size_t len) {
  char raw[PATH_MAX];
  uint32_t size = sizeof(raw);
  if (_NSGetExecutablePath(raw, &size) != 0)
    return false;
  char resolved[PATH_MAX];
  if (!realpath(raw, resolved))
    return false;
  strncpy(out, resolved, len - 1);
  out[len - 1] = '\0';
  return true;
}

bool check_accessibility_permission(void) { return AXIsProcessTrusted(); }

bool request_accessibility_permission(void) {
  CFStringRef keys[] = {kAXTrustedCheckOptionPrompt};
  CFBooleanRef values[] = {kCFBooleanTrue};
  CFDictionaryRef options = CFDictionaryCreate(
      kCFAllocatorDefault, (const void **)keys, (const void **)values, 1,
      &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
  bool trusted = AXIsProcessTrustedWithOptions(options);
  CFRelease(options);
  return trusted;
}
