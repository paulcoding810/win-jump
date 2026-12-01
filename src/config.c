#include "config.h"
#include "util.h"
#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

void config_default(Config *cfg) {
  cfg->count = 0;
  cfg->back_key = '-';
  cfg->modifiers = MOD_DEFAULT;
  cfg->debug = false;
  cfg->warning_count = 0;
}

static void warn(Config *cfg, int line, const char *fmt, ...)
    __attribute__((format(printf, 3, 4)));

static void warn(Config *cfg, int line, const char *fmt, ...) {
  char msg[MAX_WARNING_LEN - 16];
  va_list args;
  va_start(args, fmt);
  vsnprintf(msg, sizeof(msg), fmt, args);
  va_end(args);

  log_message("Config line %d: %s", line, msg);
  if (cfg->warning_count < MAX_WARNINGS) {
    snprintf(cfg->warnings[cfg->warning_count], MAX_WARNING_LEN, "line %d: %s",
             line, msg);
    cfg->warning_count++;
  }
}

static void rtrim(char *s) {
  size_t n = strlen(s);
  while (n > 0 && isspace((unsigned char)s[n - 1]))
    s[--n] = '\0';
}

// Parses `value` (after '='): "quoted", 'quoted', or bare up to whitespace/#.
static void parse_value(const char *val, char *out, size_t len) {
  out[0] = '\0';
  while (*val && isspace((unsigned char)*val))
    val++;
  char quote = (*val == '"' || *val == '\'') ? *val : 0;
  if (quote)
    val++;
  size_t i = 0;
  while (*val && i + 1 < len) {
    if (quote ? *val == quote : (isspace((unsigned char)*val) || *val == '#'))
      break;
    out[i++] = *val++;
  }
  out[i] = '\0';
}

bool config_parse_modifiers(const char *spec, unsigned *out) {
  char buf[128];
  strncpy(buf, spec, sizeof(buf) - 1);
  buf[sizeof(buf) - 1] = '\0';

  unsigned mods = 0;
  for (char *tok = strtok(buf, "+ "); tok; tok = strtok(NULL, "+ ")) {
    if (!strcasecmp(tok, "ctrl") || !strcasecmp(tok, "control"))
      mods |= MOD_CTRL;
    else if (!strcasecmp(tok, "option") || !strcasecmp(tok, "opt") ||
             !strcasecmp(tok, "alt"))
      mods |= MOD_OPTION;
    else if (!strcasecmp(tok, "cmd") || !strcasecmp(tok, "command"))
      mods |= MOD_CMD;
    else if (!strcasecmp(tok, "shift"))
      mods |= MOD_SHIFT;
    else
      return false;
  }
  if (!(mods & (MOD_CTRL | MOD_OPTION | MOD_CMD)))
    return false;
  *out = mods;
  return true;
}

void config_format_modifiers(unsigned mods, char *out, size_t len) {
  out[0] = '\0';
  const struct {
    unsigned bit;
    const char *name;
  } names[] = {{MOD_CTRL, "Ctrl"},
               {MOD_OPTION, "Option"},
               {MOD_CMD, "Cmd"},
               {MOD_SHIFT, "Shift"}};
  for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
    if (!(mods & names[i].bit))
      continue;
    if (out[0])
      strlcat(out, " + ", len);
    strlcat(out, names[i].name, len);
  }
}

static void parse_setting(Config *cfg, const char *name, const char *value,
                          int line_num) {
  if (!strcasecmp(name, "back")) {
    if (strlen(value) == 1 &&
        (isalpha((unsigned char)value[0]) || value[0] == '-'))
      cfg->back_key = tolower((unsigned char)value[0]);
    else
      warn(cfg, line_num, "invalid back key '%s' (use a-z or -)", value);
  } else if (!strcasecmp(name, "modifier") || !strcasecmp(name, "modifiers")) {
    if (!config_parse_modifiers(value, &cfg->modifiers))
      warn(cfg, line_num,
           "invalid modifier '%s' (combine ctrl, option, cmd, shift with +; "
           "include at least one of ctrl/option/cmd)",
           value);
  } else if (!strcasecmp(name, "debug")) {
    cfg->debug = !strcasecmp(value, "true") || !strcmp(value, "1") ||
                 !strcasecmp(value, "yes") || !strcasecmp(value, "on");
  } else if (strlen(name) == 1) {
    warn(cfg, line_num, "binding '%s' is outside [keymap], ignored", name);
  } else {
    warn(cfg, line_num, "unknown setting '%s', ignored", name);
  }
}

static void parse_binding(Config *cfg, const char *name, const char *value,
                          int line_num) {
  if (strlen(name) != 1 || !isalpha((unsigned char)name[0])) {
    warn(cfg, line_num, "invalid key '%s' (keys must be a single letter a-z)",
         name);
    return;
  }
  if (!value[0]) {
    warn(cfg, line_num, "key '%s' has no app", name);
    return;
  }

  char key = tolower((unsigned char)name[0]);
  for (int i = 0; i < cfg->count; i++) {
    if (cfg->bindings[i].key == key) {
      warn(cfg, line_num,
           "duplicate key '%c' (already bound on line %d), "
           "ignored",
           key, cfg->bindings[i].line);
      return;
    }
  }

  Binding *b = &cfg->bindings[cfg->count++];
  b->key = key;
  b->line = line_num;
  strncpy(b->bundle_id, value, MAX_BUNDLE_ID - 1);
  b->bundle_id[MAX_BUNDLE_ID - 1] = '\0';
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
    while (*p && isspace((unsigned char)*p))
      p++;
    rtrim(p);

    if (*p == '#' || *p == '\0')
      continue;

    if (*p == '[') {
      char *close = strchr(p, ']');
      char section[64] = {0};
      if (close && close - p - 1 < (long)sizeof(section))
        memcpy(section, p + 1, close - p - 1);
      in_keymap = !strcasecmp(section, "keymap");
      if (!in_keymap)
        warn(cfg, line_num, "unknown section '%s'; only [keymap] is used", p);
      continue;
    }

    char *eq = strchr(p, '=');
    if (!eq) {
      warn(cfg, line_num, "expected 'key = value', got '%s'", p);
      continue;
    }

    char name[64] = {0};
    size_t name_len = (size_t)(eq - p);
    if (name_len >= sizeof(name))
      name_len = sizeof(name) - 1;
    memcpy(name, p, name_len);
    rtrim(name);

    char value[MAX_BUNDLE_ID];
    parse_value(eq + 1, value, sizeof(value));

    if (!name[0]) {
      warn(cfg, line_num, "missing key before '='");
      continue;
    }

    if (in_keymap && strlen(name) == 1)
      parse_binding(cfg, name, value, line_num);
    else
      parse_setting(cfg, name, value, line_num);
  }

  fclose(f);

  for (int i = 0; i < cfg->count; i++) {
    if (cfg->bindings[i].key == cfg->back_key) {
      warn(cfg, cfg->bindings[i].line,
           "'%c = %s' ignored: '%c' is the back key", cfg->back_key,
           cfg->bindings[i].bundle_id, cfg->back_key);
      memmove(&cfg->bindings[i], &cfg->bindings[i + 1],
              (cfg->count - i - 1) * sizeof(Binding));
      cfg->count--;
      i--;
    }
  }

  log_message("Loaded %d bindings from %s (%d warnings)", cfg->count, path,
              cfg->warning_count);
  return true;
}

void config_free(Config *cfg) { cfg->count = 0; }

const char *config_lookup(Config *cfg, char key) {
  key = tolower((unsigned char)key);
  for (int i = 0; i < cfg->count; i++) {
    if (cfg->bindings[i].key == key) {
      return cfg->bindings[i].bundle_id;
    }
  }
  return NULL;
}
