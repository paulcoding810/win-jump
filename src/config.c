#include "config.h"
#include "util.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void config_default(Config *cfg) {
  cfg->count = 0;
  cfg->back_key = '-';
}

bool config_load(const char *path, Config *cfg) {
  config_default(cfg);

  FILE *f = fopen(path, "r");
  if (!f) {
    log_message("Config file not found: %s", path);
    return false;
  }

  char line[512];
  int line_num = 0;
  bool in_keymap = false;

  while (fgets(line, sizeof(line), f)) {
    line_num++;

    char *p = line;
    while (*p && isspace(*p))
      p++;

    if (*p == '#' || *p == '\0')
      continue;

    if (strncmp(p, "[keymap]", 8) == 0) {
      in_keymap = true;
      continue;
    }

    if (strncmp(p, "[", 1) == 0) {
      in_keymap = false;
      continue;
    }

    if (strncmp(p, "back", 4) == 0 && (p[4] == '=' || isspace(p[4]))) {
      char *eq = p + 4;
      while (*eq && isspace(*eq))
        eq++;
      if (*eq == '=') {
        char *val = eq + 1;
        while (*val && isspace(*val))
          val++;
        char value[16] = {0};
        if (sscanf(val, "\"%15[^\"]\"", value) != 1 &&
            sscanf(val, "'%15[^']'", value) != 1)
          sscanf(val, "%15[^ \t\n#]", value);
        if (strlen(value) == 1 &&
            (isalpha((unsigned char)value[0]) || value[0] == '-')) {
          cfg->back_key = tolower((unsigned char)value[0]);
        } else {
          log_message("Invalid back key at line %d: '%s' (use a-z or -)",
                      line_num, value);
        }
      }
      continue;
    }

    if (!in_keymap)
      continue;

    char key = 0;
    char bundle_id[MAX_BUNDLE_ID] = {0};

    if (sscanf(p, "%c = \"%255[^\"]\"", &key, bundle_id) == 2 ||
        sscanf(p, "%c = %255[^ \t\n#]", &key, bundle_id) == 2) {

      if (!isalpha(key)) {
        log_message("Invalid key at line %d: %c", line_num, key);
        continue;
      }

      key = tolower(key);

      if (cfg->count < MAX_BINDINGS) {
        cfg->bindings[cfg->count].key = key;
        strncpy(cfg->bindings[cfg->count].bundle_id, bundle_id,
                MAX_BUNDLE_ID - 1);
        cfg->count++;
      }
    }
  }

  fclose(f);

  for (int i = 0; i < cfg->count; i++) {
    if (cfg->bindings[i].key == cfg->back_key) {
      log_message("Ignoring binding %c = %s: '%c' is the back key",
                  cfg->back_key, cfg->bindings[i].bundle_id, cfg->back_key);
      memmove(&cfg->bindings[i], &cfg->bindings[i + 1],
              (cfg->count - i - 1) * sizeof(Binding));
      cfg->count--;
      i--;
    }
  }

  log_message("Loaded %d bindings from %s", cfg->count, path);
  return true;
}

void config_free(Config *cfg) { cfg->count = 0; }

const char *config_lookup(Config *cfg, char key) {
  key = tolower(key);
  for (int i = 0; i < cfg->count; i++) {
    if (cfg->bindings[i].key == key) {
      return cfg->bindings[i].bundle_id;
    }
  }
  return NULL;
}
