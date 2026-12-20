#pragma once
// ~/.config/just-desktops/config, read once at start. config_load starts from the defaults, so the tests, which call it again, read the file alone.
#include "common.h"

typedef enum { SW_OFF, SW_LIST, SW_SQUARE } sw_style_t;
typedef enum { MB_OFF, MB_STRIP, MB_ICON } menubar_mode_t;

void config_set_app_mode(bool app); // before config_load: the app defaults to strip and never has no item
void config_load(void);
#define CONFIG_EVERY (-1) // config_assign for an app set to `= none`: on every desktop, hidden when the desktop changes
int config_assign(const char *bundle_id); // desktop an app is pinned to, CONFIG_EVERY for `= none`, 0 when not pinned
bool config_no_preview(const char *bundle_id); // the square switcher never screenshots this app's windows
bool config_border(void);
sw_style_t config_switcher_style(void); // off: ⌥Tab cycles instantly with no panel
menubar_mode_t config_menubar(void); // strip: window glyphs; icon: only the app glyph; off: no item
CGEventFlags config_modifier(void); // base modifier flag of every hotkey: option (default), command or control
const char *config_app_key(int64_t key);
bool config_prefix_new(void);
int config_workspaces(void); // number of desktops: how many keys are bound
int config_key(int i);       // virtual keycode of desktop i + 1
char config_key_char(int i); // that key as an uppercase character

// The value parsers, exposed for the tests. Each returns true and sets *out when v is valid (keywords in any case),
// false and leaves *out alone otherwise.
bool config_parse_bool(const char *v, bool *out); // on|off
bool config_parse_switcher(const char *v, sw_style_t *out); // list|on, square, off (instant, no panel)
bool config_parse_modifier(const char *v, CGEventFlags *out); // opt|option|alt, cmd|command, ctrl|control
bool config_parse_menubar(const char *v, menubar_mode_t *out); // on|strip, icon, off
// Up to JD_MAX_WS keycodes into codes; returns how many. *skipped (may be NULL) counts the tokens left out: not a single digit or letter, repeats, beyond JD_MAX_WS.
int config_parse_keys(const char *list, int *codes, int *skipped);
