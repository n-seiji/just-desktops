#pragma once
// The process lifecycle (main.m) and the .app bundle (app.m).
#include <stdbool.h>
#include <stddef.h>

bool jd_app_mode(void); // running as dev.n-seiji.just-desktops.app
void jd_quit(void);     // put every parked window back and exit(0): the one clean way out
void jd_restart(void);  // put every parked window back and start this executable again
// Put every parked window back, exit(0), and let the update script's swap step replace this bundle with
// new_app and open it. Returns false, having changed nothing, when that step could not be started.
bool jd_update(const char *script, const char *new_app);
bool jd_temp_path(const char *name, char *path, size_t cap); // a file in the per-user temp directory (mode 0700)
bool jd_app_path(char *path, size_t cap); // the .app this runs from, or the executable when it is not in one

void app_wait_accessibility(void); // first-run panel; returns once Accessibility is granted
void app_set(const char *key, const char *value); // write one config key, then jd_restart
void app_open_config(void);
typedef enum { LOGIN_OFF, LOGIN_ON, LOGIN_NEEDS_APPROVAL } login_state_t; // the last: waiting for approval in System Settings
login_state_t app_login_state(void);
void app_toggle_login(void);
void app_open_about(void);
void app_check_update(void); // "Get Latest Version…": ask GitHub, then offer the update (update.m)
