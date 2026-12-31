/* src/native/host/config.c — the native executable's settings (config.h).
 *
 * The persistent settings have dotted keys (the settings table below). A
 * config file sets them by key ([memcard] port1 = ... is memcard.port1),
 * --set KEY=VALUE from the command line, and the short flags (--fast,
 * --memcard, ...) are aliases for --set. Relative paths in a file are
 * relative to it. */

#include <math.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "config.h"
#include "tomlc17.h"

FILE *config_log;

#define LOG (config_log ? config_log : stderr)

int config_parse_log_level(const char *s) {
  static const char *const names[] = {"debug", "info", "warn", "error"};

  for (int i = 0; i < 4; i++) {
    if (strcmp(s, names[i]) == 0 || (s[0] == names[i][0] && s[1] == '\0')) {
      return i;
    }
  }
  return -1;
}

/* Pad bits in PsyZ's order (sdl3_common.h keyb_p1): bit i of the pressed
   mask; the report holds them active-low. */
static const char *const button_names[16] = {
    "l2",     "r2", "l1", "r1",    "triangle", "circle", "cross", "square",
    "select", "l3", "r3", "start", "up",       "right",  "down",  "left"};

int config_parse_buttons(const char *s, unsigned *mask) {
  *mask = 0;
  while (*s != '\0' && *s != ':') {
    size_t n = strcspn(s, "+:");
    int i;

    for (i = 0; i < 16; i++) {
      if (strlen(button_names[i]) == n && strncmp(s, button_names[i], n) == 0) {
        break;
      }
    }
    if (i == 16) {
      fprintf(LOG, "native: unknown button '%.*s'\n", (int)n, s);
      return 1;
    }
    *mask |= 1u << i;
    s += n;
    if (*s == '+') {
      s++;
    }
  }
  return 0;
}

int config_parse_press(const char *arg, int *frame, unsigned *buttons,
                       int *hold) {
  const char *b = strchr(arg, ':'), *c;

  if (b == NULL) {
    return 1;
  }
  c = strchr(b + 1, ':');
  if (config_parse_buttons(b + 1, buttons) != 0) {
    return 2;
  }
  *frame = atoi(arg);
  *hold = c ? atoi(c + 1) : 4;
  return 0;
}

int config_level_valid(int level) {
  return level >= 10 && level <= 64 && level % 10 <= 5;
}

int config_parse_warp(const char *arg, int *frame, int *level) {
  const char *b = strchr(arg, ':');

  if (b == NULL || atoi(arg) <= 0) {
    return 1;
  }
  *frame = atoi(arg);
  *level = atoi(b + 1);
  return 0;
}

/* SpyroState's names (include/spyro_state.h) by value, without SPYRO_ST_;
   warp_test.c checks each against the enum. */
static const char *const spyro_state_names[] = {
    "IDLE",
    "WALK",
    "RUN",
    "STOP",
    "TURN_AROUND",
    "JUMP",
    "FALL",
    "HURT_TINT",
    "FACE_TARGET",
    "SIDESTEP_L1",
    "SIDESTEP_R1",
    "CHARGE",
    "CHARGE_BONK",
    "TEETER",
    "HURT",
    "GLIDE",
    "GLIDE_DROP",
    "LIFT",
    "FIDGET_0",
    "SLIDE",
    "CHARGE_AIR",
    "JOG",
    "KNOCKBACK",
    "GLIDE_SLOW",
    "SUPERCHARGE_AIR",
    "HURT_PINNED",
    "SCRIPTED_WALK",
    "HURT_LONG",
    "KNOCKBACK_2",
    "HAZARD",
    "DEATH",
    "DEATH_PINNED",
    "FLY",
    "FLY_CLIMB",
    "FLY_DIVE",
    "SCRIPTED_HOLD",
    "FIDGET_1",
    "FIDGET_2",
    "FIDGET_3",
    "FIDGET_4",
    "FIDGET_5",
    "FIDGET_6",
    "FIDGET_7",
    "FIDGET_8",
    "SUPERCHARGE",
};
enum {
  N_SPYRO_STATES = sizeof(spyro_state_names) / sizeof(spyro_state_names[0])
};

int config_parse_spyro_state(const char *arg, int *frame, int *state) {
  const char *s = strchr(arg, ':');
  char *end;
  long n;

  if (s == NULL || atoi(arg) <= 0 || *++s == '\0') {
    return 1;
  }
  n = strtol(s, &end, 10);
  if (*end != '\0') {
    for (n = 0; n < N_SPYRO_STATES; n++) {
      if (strcasecmp(s, spyro_state_names[n]) == 0) {
        break;
      }
    }
  }
  if (n < 0 || n >= N_SPYRO_STATES) {
    return 1;
  }
  *frame = atoi(arg);
  *state = (int)n;
  return 0;
}

int config_parse_aspect(const char *s, double *aspect) {
  char *end;
  double w, h = 1;

  if (strcmp(s, "auto") == 0) {
    *aspect = 0;
    return 0;
  }
  w = strtod(s, &end);
  if (end == s) {
    return 1;
  }
  if (*end == ':') {
    const char *hs = end + 1;

    h = strtod(hs, &end);
    if (end == hs) {
      return 1;
    }
  }
  if (*end != '\0' || !(w > 0 && h > 0)) {
    return 1;
  }
  w /= h;
  if (w < CONFIG_ASPECT_MIN - 1e-9 || w > CONFIG_ASPECT_MAX + 1e-9) {
    return 1;
  }
  *aspect = w;
  return 0;
}

int config_aspect_request_width(double aspect) {
  /* A multiple of 5, so the canvas is a whole number of game pixels (8 per
     5): PsyZ presents nothing for a canvas it has to round. */
  int w = 5 * (int)lround(CONFIG_VIEW_LINES * aspect / 5);

  return w < 320 ? 320 : w > 640 ? 640 : w;
}

int config_takes_value(const char *arg) {
  static const char *const flags[] = {
      "--frames",  "--set",
      "--disc",    "--screenshot",
      "--shot",    "--press",
      "--warp",    "--spyro-state",
      "--memcard", "--memcard2",
      "--wav",     "--log-level",
      "--capture", "--resolution-scale",
      "--aspect",  "--fps",
  };

  for (size_t i = 0; i < sizeof(flags) / sizeof(flags[0]); i++) {
    if (strcmp(arg, flags[i]) == 0) {
      return 1;
    }
  }
  return 0;
}

int config_scan_args(int argc, char **argv, const char *paths[CONFIG_MAX_FILES],
                     int *n, int *none) {
  *n = 0;
  *none = 0;
  for (int i = 1; i < argc; i++) {
    if (strcmp(argv[i], "--config") == 0 && i + 1 < argc) {
      if (*n == CONFIG_MAX_FILES) {
        return 1;
      }
      paths[(*n)++] = argv[++i];
    } else if (strcmp(argv[i], "--no-config") == 0) {
      *none = 1;
    } else if (config_takes_value(argv[i]) && i + 1 < argc) {
      i++; /* a value, even one that reads --config */
    }
  }
  return *none && *n > 0;
}

/* --- the settings table --- */

/* SET_CHOICE values, in the order of the enum or int they are stored as. */
static const char *const stick_modes[] = {"original", "radial", NULL};
static const char *const pad_modes[] = {"digital", "analog", NULL};
static const char *const camera_modes[] = {"original", "analog", NULL};
static const char *const hud_modes[] = {"center", "edges", NULL};

enum setting_kind {
  SET_PATH,
  SET_BOOL,
  SET_LOG_LEVEL,
  SET_NUMBER,
  SET_INT,
  SET_CHOICE,
  SET_LEVEL,
  SET_RANGE,
  SET_ASPECT,
  SET_INT_OR_AUTO,
  SET_KEYS
};
static const struct setting {
  const char *key;
  enum setting_kind kind;
  size_t offset;   /* into NativeSettings */
  double min, max; /* SET_NUMBER's, SET_INT's and SET_INT_OR_AUTO's range */
  /* SET_CHOICE's values, NULL-terminated: the field (an int or enum) holds
     the index of the one chosen. */
  const char *const *choices;
} settings[] = {
/* Every field is given, so -Wextra's missing-initializer check stays quiet. */
#define SETTING(key, kind, member)                                             \
  {key, kind, offsetof(NativeSettings, member), 0, 0, NULL}
#define NUMBER(key, member, min, max)                                          \
  {key, SET_NUMBER, offsetof(NativeSettings, member), min, max, NULL}
#define INTEGER(key, member, min, max)                                         \
  {key, SET_INT, offsetof(NativeSettings, member), min, max, NULL}
#define CHOICE(key, member, choices)                                           \
  {key, SET_CHOICE, offsetof(NativeSettings, member), 0, 0, choices}
#define STICK(name, i)                                                         \
  CHOICE("input." name ".mode", stick[i].mode, stick_modes),                   \
      SETTING("input." name ".range", SET_RANGE, stick[i].range),              \
      NUMBER("input." name ".curve", stick[i].curve, 0.1, 5)
#define KEYS(button, i) SETTING("input.keyboard." button, SET_KEYS, keyboard[i])
    SETTING("disc", SET_PATH, disc),
    SETTING("memcard.port1", SET_PATH, card[0]),
    SETTING("memcard.port2", SET_PATH, card[1]),
    SETTING("debug.fast", SET_BOOL, fast),
    SETTING("debug.deterministic", SET_BOOL, deterministic),
    SETTING("debug.log_level", SET_LOG_LEVEL, log_level),
    SETTING("debug.overlay", SET_BOOL, overlay),
    SETTING("debug.start.level", SET_LEVEL, start_level),
    SETTING("debug.start.direct", SET_BOOL, start_direct),
    SETTING("debug.start.save", SET_PATH, start_save),
    INTEGER("debug.cull_margin", cull_margin, 0, 256),
    CHOICE("input.pad", analog, pad_modes),
    STICK("analog.left", 0),
    STICK("analog.right", 1),
    CHOICE("input.camera.mode", camera_analog, camera_modes),
    SETTING("input.camera.invert", SET_BOOL, camera_invert),
    NUMBER("input.camera.speed", camera_speed, 0.1, 8),
    NUMBER("input.camera.boost", camera_boost, 1, 8),
    NUMBER("input.camera.boost_time", camera_boost_time, 0, 10),
    KEYS("l2", 0),
    KEYS("r2", 1),
    KEYS("l1", 2),
    KEYS("r1", 3),
    KEYS("triangle", 4),
    KEYS("circle", 5),
    KEYS("cross", 6),
    KEYS("square", 7),
    KEYS("select", 8),
    KEYS("l3", 9),
    KEYS("r3", 10),
    KEYS("start", 11),
    KEYS("up", 12),
    KEYS("right", 13),
    KEYS("down", 14),
    KEYS("left", 15),
#define INT_OR_AUTO(key, member, min, max)                                     \
  {key, SET_INT_OR_AUTO, offsetof(NativeSettings, member), min, max, NULL}
    INT_OR_AUTO("video.resolution_scale", resolution_scale, 1, 8),
    SETTING("video.aspect", SET_ASPECT, aspect),
    CHOICE("video.hud", hud_edges, hud_modes),
    INT_OR_AUTO("video.fps", fps, CONFIG_FPS_MIN, CONFIG_FPS_MAX),
    SETTING("video.interpolate", SET_BOOL, interpolate),
#undef INT_OR_AUTO
#undef KEYS
#undef STICK
#undef CHOICE
#undef INTEGER
#undef NUMBER
#undef SETTING
};

static const struct setting *find_setting(const char *key) {
  for (size_t i = 0; i < sizeof(settings) / sizeof(settings[0]); i++) {
    if (strcmp(settings[i].key, key) == 0) {
      return &settings[i];
    }
  }
  return NULL;
}

static const char *setting_want(const struct setting *t) {
  switch (t->kind) {
  case SET_PATH:
    return "a string";
  case SET_BOOL:
    return "true or false";
  case SET_LOG_LEVEL:
    return "\"debug\", \"info\", \"warn\" or \"error\"";
  case SET_CHOICE: {
    static char want[128];
    size_t n = 0;

    want[0] = '\0';
    for (int i = 0; t->choices[i] != NULL && n < sizeof(want); i++) {
      const char *sep = i == 0 ? "" : t->choices[i + 1] == NULL ? " or " : ", ";

      n += (size_t)snprintf(want + n, sizeof(want) - n, "%s\"%s\"", sep,
                            t->choices[i]);
    }
    return want;
  }
  case SET_LEVEL:
    return "0 or a level id (10 Artisans .. 64 Gnasty's Loot)";
  case SET_RANGE:
    return "[inner, outer] with 0 <= inner < outer <= 1";
  case SET_ASPECT:
    return "\"auto\" or a width:height from 4:3 to 8:3 (\"16:9\")";
  case SET_KEYS:
    return "a key name or an array of up to 4 (\"k\", [\"k\", \"space\"], [] "
           "for none), not escape, f4, f6, grave or equals";
  case SET_NUMBER:
  case SET_INT:
  case SET_INT_OR_AUTO: {
    static char want[64];

    snprintf(want, sizeof(want), "%s from %g to %g",
             t->kind == SET_INT_OR_AUTO ? "\"auto\" or a whole number"
             : t->kind == SET_INT       ? "a whole number"
                                        : "a number",
             t->min, t->max);
    return want;
  }
  }
  return "";
}

/* Stores VALUE (a string, kept by reference) in T's field of S; 0 if it is
   not a valid value. */
static int store_setting(NativeSettings *s, const struct setting *t,
                         const char *value) {
  void *field = (char *)s + t->offset;

  switch (t->kind) {
  case SET_PATH:
    *(const char **)field = value;
    return 1;
  case SET_BOOL:
    if (strcmp(value, "true") != 0 && strcmp(value, "false") != 0) {
      return 0;
    }
    *(int *)field = value[0] == 't';
    return 1;
  case SET_LOG_LEVEL: {
    int level = config_parse_log_level(value);

    if (level < 0) {
      return 0;
    }
    *(int *)field = level;
    return 1;
  }
  case SET_NUMBER: {
    char *end;
    double v = strtod(value, &end);

    if (end == value || *end != '\0' || !(v >= t->min && v <= t->max)) {
      return 0;
    }
    *(double *)field = v;
    return 1;
  }
  case SET_LEVEL: {
    char *end;
    long v = strtol(value, &end, 10);

    if (end == value || *end != '\0' ||
        (v != 0 && !config_level_valid((int)v))) {
      return 0;
    }
    *(int *)field = (int)v;
    return 1;
  }
  case SET_INT_OR_AUTO:
    if (strcmp(value, "auto") == 0) {
      *(int *)field = 0;
      return 1;
    }
    /* fall through: a whole number in range */
  case SET_INT: {
    char *end;
    long v = strtol(value, &end, 10);

    if (end == value || *end != '\0' || v < t->min || v > t->max) {
      return 0;
    }
    *(int *)field = (int)v;
    return 1;
  }
  case SET_ASPECT:
    return config_parse_aspect(value, (double *)field) == 0;
  case SET_RANGE: {
    /* "inner,outer", optionally in brackets and spaced: [0.1, 0.95] */
    static const char blank[] = " \t";
    double v[2];
    const char *p = value + strspn(value, blank);
    int bracket = *p == '[';
    char *end;

    p += bracket;
    for (int i = 0; i < 2; i++) {
      v[i] = strtod(p, &end);
      if (end == p) {
        return 0;
      }
      p = end + strspn(end, blank);
      if (i == 0 && *p++ != ',') {
        return 0;
      }
    }
    if (bracket && *p++ != ']') {
      return 0;
    }
    p += strspn(p, blank);
    if (*p != '\0' || !(v[0] >= 0 && v[0] < v[1] && v[1] <= 1)) {
      return 0;
    }
    ((double *)field)[0] = v[0];
    ((double *)field)[1] = v[1];
    return 1;
  }
  case SET_KEYS: {
    /* Key names split by commas (a TOML array arrives joined): "k, space";
       "" unbinds the button. */
    static const char blank[] = " \t";
    unsigned char keys[KEYMAP_KEYS] = {0};
    const char *p = value + strspn(value, blank);
    int n = 0;

    while (*p != '\0') {
      size_t len = strcspn(p, ", \t");
      int key = keymap_key(p, (int)len);

      if (key == 0 || keymap_reserved(key) || n == KEYMAP_KEYS) {
        return 0;
      }
      keys[n++] = (unsigned char)key;
      p += len;
      p += strspn(p, blank);
      if (*p == ',') {
        p++;
        p += strspn(p, blank);
        if (*p == '\0') {
          return 0;
        }
      } else if (*p != '\0') {
        return 0;
      }
    }
    memcpy(field, keys, sizeof(keys));
    return 1;
  }
  case SET_CHOICE:
    for (int i = 0; t->choices[i] != NULL; i++) {
      if (strcmp(value, t->choices[i]) == 0) {
        *(int *)field = i;
        return 1;
      }
    }
    return 0;
  }
  return 0;
}

int config_set(NativeSettings *s, const char *flag, const char *key,
               const char *value) {
  const struct setting *t = find_setting(key);

  if (t == NULL) {
    fprintf(LOG, "native: %s: unknown setting %s\n", flag, key);
    return 1;
  }
  if (!store_setting(s, t, value)) {
    fprintf(LOG, "native: %s: %s must be %s\n", flag, key, setting_want(t));
    return 1;
  }
  if (t->offset == offsetof(NativeSettings, disc)) {
    s->disc_file = NULL;
  }
  return 0;
}

/* --- config files --- */

const char *config_relative_path(const char *config_file, const char *path) {
  const char *slash = strrchr(config_file, '/');
  size_t dir = slash ? (size_t)(slash - config_file) + 1 : 0;
  char *p;

  if (path[0] == '/' || dir == 0 || strcmp(path, "none") == 0) {
    return path;
  }
  p = malloc(dir + strlen(path) + 1);
  if (p == NULL) {
    return path;
  }
  memcpy(p, config_file, dir);
  strcpy(p + dir, path);
  return p;
}

/* A copy that outlives the parse result (the settings point at it). */
static const char *keep(const char *s) {
  char *p = malloc(strlen(s) + 1);

  return p ? strcpy(p, s) : s;
}

/* Whether some setting's key is under the table KEY ("input.analog"). */
static int is_table(const char *key) {
  size_t n = strlen(key);

  for (size_t i = 0; i < sizeof(settings) / sizeof(settings[0]); i++) {
    if (strncmp(settings[i].key, key, n) == 0 && settings[i].key[n] == '.') {
      return 1;
    }
  }
  return 0;
}

static int config_value(NativeSettings *s, const char *file, const char *key,
                        toml_datum_t v) {
  const struct setting *t = find_setting(key);
  const char *value = NULL;
  char buf[128]; /* a number, range or key list, formatted for store_setting */

  if (t == NULL) {
    if (is_table(key)) {
      /* [[key]] parses as an array of tables. */
      fprintf(LOG, "native: %s:%d: %s must be a table%s\n", file, v.lineno, key,
              v.type == TOML_ARRAY ? ", not an array of tables" : "");
    } else {
      fprintf(LOG, "native: %s:%d: unknown key %s\n", file, v.lineno, key);
    }
    return 1;
  }
  if (t->kind == SET_BOOL && v.type == TOML_BOOLEAN) {
    value = v.u.boolean ? "true" : "false";
  } else if (t->kind == SET_NUMBER &&
             (v.type == TOML_FP64 || v.type == TOML_INT64)) {
    snprintf(buf, sizeof(buf), "%.17g",
             v.type == TOML_FP64 ? v.u.fp64 : (double)v.u.int64);
    value = buf;
  } else if ((t->kind == SET_LEVEL || t->kind == SET_INT ||
              t->kind == SET_INT_OR_AUTO) &&
             v.type == TOML_INT64) {
    snprintf(buf, sizeof(buf), "%lld", (long long)v.u.int64);
    value = buf;
  } else if (t->kind == SET_RANGE && v.type == TOML_ARRAY &&
             v.u.arr.size == 2) {
    double e[2];

    for (int i = 0; i < 2; i++) {
      toml_datum_t d = v.u.arr.elem[i];

      e[i] = d.type == TOML_FP64    ? d.u.fp64
             : d.type == TOML_INT64 ? (double)d.u.int64
                                    : -1.0; /* rejected by store_setting */
    }
    snprintf(buf, sizeof(buf), "%.17g,%.17g", e[0], e[1]);
    value = buf;
  } else if (t->kind == SET_KEYS && v.type == TOML_ARRAY) {
    size_t n = 0;

    buf[0] = '\0';
    value = buf;
    for (int i = 0; i < v.u.arr.size && value != NULL; i++) {
      toml_datum_t d = v.u.arr.elem[i];

      if (d.type != TOML_STRING || strchr(d.u.s, ',') != NULL ||
          (n += (size_t)snprintf(buf + n, sizeof(buf) - n, "%s%s", i ? "," : "",
                                 d.u.s)) >= sizeof(buf)) {
        value = NULL;
      }
    }
  } else if (t->kind == SET_NUMBER || t->kind == SET_LEVEL ||
             t->kind == SET_INT || t->kind == SET_RANGE ||
             (t->kind == SET_INT_OR_AUTO &&
              !(v.type == TOML_STRING && strcmp(v.u.s, "auto") == 0))) {
    value = NULL;
  } else if (t->kind == SET_PATH && v.type == TOML_STRING) {
    /* The settings point at a path, so it outlives the parse result. */
    value = config_relative_path(file, v.u.s);
    if (value == v.u.s) {
      value = keep(value);
    }
  } else if (t->kind != SET_BOOL && v.type == TOML_STRING) {
    value = v.u.s; /* parsed into the setting, not kept */
  }
  if (value == NULL || !store_setting(s, t, value)) {
    fprintf(LOG, "native: %s:%d: %s must be %s\n", file, v.lineno, key,
            setting_want(t));
    return 1;
  }
  if (t->offset == offsetof(NativeSettings, disc)) {
    s->disc_file = file;
  }
  return 0;
}

/* Applies every value in TABLE, PREFIX naming the table ("" at the top).
   Goes on past a bad key, so a file's problems are all reported at once. */
static int config_table(NativeSettings *s, const char *file, const char *prefix,
                        toml_datum_t table) {
  int err = 0;

  for (int i = 0; i < table.u.tab.size; i++) {
    char key[256];
    toml_datum_t v = table.u.tab.value[i];
    const struct setting *t;

    snprintf(key, sizeof(key), "%s%s%s", prefix, prefix[0] ? "." : "",
             table.u.tab.key[i]);
    if (v.type != TOML_TABLE) {
      err |= config_value(s, file, key, v);
    } else if (is_table(key)) {
      err |= config_table(s, file, key, v);
    } else if ((t = find_setting(key)) != NULL) {
      fprintf(LOG, "native: %s:%d: %s must be %s\n", file, v.lineno, key,
              setting_want(t));
      err = 1;
    } else {
      fprintf(LOG, "native: %s:%d: unknown table %s\n", file, v.lineno, key);
      err = 1;
    }
  }
  return err;
}

static int apply(NativeSettings *s, const char *name, toml_result_t r) {
  int err;

  if (!r.ok) {
    fprintf(LOG, "native: %s: %s\n", name, r.errmsg);
    toml_free(r);
    return 1;
  }
  err = config_table(s, name, "", r.toptab);
  toml_free(r);
  return err;
}

int config_load_file(NativeSettings *s, const char *path, int optional) {
  FILE *f = fopen(path, "rb");
  toml_result_t r;

  if (f == NULL) {
    if (optional) {
      return 0;
    }
    fprintf(LOG, "native: cannot read config %s\n", path);
    return 1;
  }
  r = toml_parse_file_named(f, path);
  fclose(f);
  return apply(s, keep(path), r);
}

int config_load_string(NativeSettings *s, const char *name, const char *text) {
  return apply(s, keep(name), toml_parse_named(text, (int)strlen(text), name));
}
