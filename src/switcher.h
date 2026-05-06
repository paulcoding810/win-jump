#ifndef SWITCHER_H
#define SWITCHER_H

#include <stdbool.h>

typedef struct Switcher Switcher;

Switcher *switcher_create(void);
void switcher_destroy(Switcher *sw);
bool switcher_activate(Switcher *sw, const char *bundle_id);
bool switcher_activate_previous(Switcher *sw);
void switcher_reload_config(Switcher *sw);
void switcher_list_apps(void);

#endif
