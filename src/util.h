#ifndef UTIL_H
#define UTIL_H

#include <stdbool.h>
#include <unistd.h>

char *get_config_path(void);
char *get_socket_path(void);
char *get_log_path(void);
char *get_data_dir(void);
bool ensure_data_dir(void);
void log_message(const char *fmt, ...);
bool check_accessibility_permission(void);
bool request_accessibility_permission(void);

#endif
