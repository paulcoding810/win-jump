#ifndef SWITCHER_H
#define SWITCHER_H

#include <stdbool.h>
#include <stddef.h>

typedef enum { APP_NOT_FOUND, APP_BY_BUNDLE_ID, APP_BY_NAME } AppResolution;

typedef struct Switcher Switcher;

Switcher *switcher_create(void);
void switcher_destroy(Switcher *sw);
bool switcher_activate(Switcher *sw, const char *bundle_id);
bool switcher_activate_previous(Switcher *sw);
void switcher_clear_cache(Switcher *sw);
void switcher_list_apps(bool installed, const char *filter);
AppResolution switcher_resolve_app(const char *name_or_id, char *bundle_id_out,
                                   size_t bundle_id_len, char *path_out,
                                   size_t path_len);

#endif
