#ifndef CONFIG_H
#define CONFIG_H

#include <stdbool.h>
#include <stddef.h>

#define MAX_BINDINGS 26
#define MAX_BUNDLE_ID 256
#define MAX_WARNINGS 32
#define MAX_WARNING_LEN 200

#define MOD_CTRL 1u
#define MOD_OPTION 2u
#define MOD_CMD 4u
#define MOD_SHIFT 8u
#define MOD_DEFAULT (MOD_CTRL | MOD_OPTION)

typedef struct {
  char key;
  char bundle_id[MAX_BUNDLE_ID];
  int line;
} Binding;

typedef struct {
  Binding bindings[MAX_BINDINGS];
  int count;
  char back_key;
  unsigned modifiers;
  bool debug;
  char warnings[MAX_WARNINGS][MAX_WARNING_LEN];
  int warning_count;
} Config;

bool config_load(const char *path, Config *cfg);
void config_free(Config *cfg);
const char *config_lookup(Config *cfg, char key);
void config_default(Config *cfg);
bool config_parse_modifiers(const char *spec, unsigned *out);
void config_format_modifiers(unsigned mods, char *out, size_t len);

#endif
