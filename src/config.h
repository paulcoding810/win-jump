#ifndef CONFIG_H
#define CONFIG_H

#include <stdbool.h>

#define MAX_BINDINGS 26
#define MAX_BUNDLE_ID 256

typedef struct {
    char key;
    char bundle_id[MAX_BUNDLE_ID];
} Binding;

typedef struct {
    Binding bindings[MAX_BINDINGS];
    int count;
    char back_key;
} Config;

bool config_load(const char *path, Config *cfg);
void config_free(Config *cfg);
const char *config_lookup(Config *cfg, char key);
void config_default(Config *cfg);

#endif
