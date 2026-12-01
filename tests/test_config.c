#include "config.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int failures;
static char dir[] = "/tmp/winjump-test-XXXXXX";

#define CHECK(cond)                                                            \
  do {                                                                         \
    if (!(cond)) {                                                             \
      fprintf(stderr, "%s:%d: %s: FAILED %s\n", __FILE__, __LINE__, name,      \
              #cond);                                                          \
      failures++;                                                              \
    }                                                                          \
  } while (0)

static Config load(const char *text) {
  char path[256];
  snprintf(path, sizeof(path), "%s/rc", dir);
  FILE *f = fopen(path, "w");
  fputs(text, f);
  fclose(f);
  Config cfg;
  config_load(path, &cfg);
  return cfg;
}

static bool has_warning(const Config *cfg, const char *needle) {
  for (int i = 0; i < cfg->warning_count; i++)
    if (strstr(cfg->warnings[i], needle))
      return true;
  return false;
}

static void test_defaults(void) {
  const char *name = "defaults";
  Config c = load("");
  CHECK(c.count == 0);
  CHECK(c.back_key == '-');
  CHECK(c.modifiers == MOD_DEFAULT);
  CHECK(!c.debug);
  CHECK(c.warning_count == 0);
}

static void test_bindings(void) {
  const char *name = "bindings";
  Config c = load("# comment\n[KeyMap]\nA = com.apple.Safari\n"
                  "c = \"com.google.Chrome\"  # quoted\nk = Calculator\n");
  CHECK(c.count == 3);
  CHECK(c.warning_count == 0);
  CHECK(!strcmp(config_lookup(&c, 'a'), "com.apple.Safari"));
  CHECK(!strcmp(config_lookup(&c, 'C'), "com.google.Chrome"));
  CHECK(!strcmp(config_lookup(&c, 'k'), "Calculator"));
  CHECK(config_lookup(&c, 'z') == NULL);
}

static void test_back_key(void) {
  const char *name = "back key";
  CHECK(load("back = q\n").back_key == 'q');
  CHECK(load("back = \"-\"\n").back_key == '-');
  CHECK(load("back = 'X'\n").back_key == 'x');
  Config c = load("back = ;\n");
  CHECK(c.back_key == '-');
  CHECK(has_warning(&c, "invalid back key"));
  c = load("back = minus\n");
  CHECK(c.back_key == '-');
}

static void test_back_shadows_binding(void) {
  const char *name = "back shadows binding";
  Config c = load("back = a\n[keymap]\na = com.apple.Safari\nb = com.b\n");
  CHECK(c.count == 1);
  CHECK(config_lookup(&c, 'a') == NULL);
  CHECK(has_warning(&c, "is the back key"));
}

static void test_bad_lines(void) {
  const char *name = "bad lines";
  Config c = load("s = com.apple.Safari\n"
                  "[keymap]\n"
                  "f: com.apple.finder\n"
                  "1 = com.apple.Notes\n"
                  "n = com.apple.Notes\n"
                  "n = com.apple.TextEdit\n"
                  "x =\n"
                  "[other]\n"
                  "colour = blue\n");
  CHECK(c.count == 1);
  CHECK(!strcmp(config_lookup(&c, 'n'), "com.apple.Notes"));
  CHECK(has_warning(&c, "line 1: binding 's' is outside [keymap]"));
  CHECK(has_warning(&c, "line 3: expected 'key = value'"));
  CHECK(has_warning(&c, "line 4: invalid key '1'"));
  CHECK(has_warning(&c, "line 6: duplicate key 'n'"));
  CHECK(has_warning(&c, "line 7: key 'x' has no app"));
  CHECK(has_warning(&c, "line 8: unknown section"));
  CHECK(has_warning(&c, "line 9: unknown setting 'colour'"));
}

static void test_modifiers(void) {
  const char *name = "modifiers";
  unsigned m = 0;
  CHECK(config_parse_modifiers("ctrl+option", &m) && m == MOD_DEFAULT);
  CHECK(config_parse_modifiers("Control + Alt + Shift", &m) &&
        m == (MOD_CTRL | MOD_OPTION | MOD_SHIFT));
  CHECK(config_parse_modifiers("cmd", &m) && m == MOD_CMD);
  CHECK(!config_parse_modifiers("shift", &m));
  CHECK(!config_parse_modifiers("ctrl+hyper", &m));
  CHECK(!config_parse_modifiers("", &m));

  Config c = load("modifier = ctrl+shift\n");
  CHECK(c.modifiers == (MOD_CTRL | MOD_SHIFT));
  c = load("modifier = shift\n");
  CHECK(c.modifiers == MOD_DEFAULT);
  CHECK(has_warning(&c, "invalid modifier"));

  char buf[64];
  config_format_modifiers(MOD_CTRL | MOD_CMD, buf, sizeof(buf));
  CHECK(!strcmp(buf, "Ctrl + Cmd"));
}

static void test_debug(void) {
  const char *name = "debug";
  CHECK(load("debug = true\n").debug);
  CHECK(load("debug = on\n").debug);
  CHECK(!load("debug = false\n").debug);
}

int main(void) {
  if (!mkdtemp(dir)) {
    perror("mkdtemp");
    return 1;
  }
  setenv("HOME", dir, 1);

  test_defaults();
  test_bindings();
  test_back_key();
  test_back_shadows_binding();
  test_bad_lines();
  test_modifiers();
  test_debug();

  char cmd[300];
  snprintf(cmd, sizeof(cmd), "rm -rf '%s'", dir);
  system(cmd);

  if (failures) {
    fprintf(stderr, "%d check(s) failed\n", failures);
    return 1;
  }
  printf("config tests passed\n");
  return 0;
}
