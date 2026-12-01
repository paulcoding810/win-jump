#ifndef UTIL_H
#define UTIL_H

#include <stdarg.h>
#include <stdbool.h>
#include <unistd.h>

#define LOG_MAX_BYTES (1024 * 1024)

char *get_config_path(void);
char *get_socket_path(void);
char *get_log_path(void);
char *get_data_dir(void);
bool ensure_data_dir(void);
void log_set_echo(bool echo);
void log_set_verbose(bool verbose);
void log_message(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void log_debug(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
bool check_accessibility_permission(void);
bool request_accessibility_permission(void);
bool get_executable_path(char *out, size_t len);

#endif
