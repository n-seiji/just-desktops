#include "wm.h"
#include "wm_priv.h"
#include "apps.h"
#include "hist.h"

// The focus history behind ⌥[ and ⌥], across desktops, and holding it while ⌥Tab steps through windows.

static hist_t hist = {.at = -1};
static double hold_until; // until then, only the window wm_history went to is recorded; 0 when recording
static bool hold_switcher; // ⌥Tab is stepping through windows: they are not recorded
static unsigned history_gen;

static void remember_use(uint32_t wid) {
    static uint64_t serial;
    win_t *w = wm_find_win(wid);
    if (w) w->used = ++serial;
}

// The focused window is on this desktop: remember it, and put it in the history unless a ⌥[ or ⌥Tab is under way.
void wm_history_visit(uint32_t wid) {
    if (hold_switcher) return;
    bool target = hist.at >= 0 && wid == hist.wid[hist.at];
    if (target || CFAbsoluteTimeGetCurrent() >= hold_until) {
        remember_use(wid);
        hold_until = 0;
        hist_visit(&hist, wid);
    }
}

void wm_history_hold(void) { hold_switcher = true; }

void wm_history_release(uint32_t wid) {
    hold_switcher = false;
    if (!wid) {
        wm_set_trigger("hotkey");
        wm_on_focus(); // no focus notice follows the release, so record the window it ended on
        return;
    }
    // Asking macOS now may still name an earlier Tab's window, so record the one we focused. A late notice
    // of an earlier window stays unrecorded until wid's own notice (or the settle time) ends the hold.
    remember_use(wid);
    hist_visit(&hist, wid);
    hold_until = CFAbsoluteTimeGetCurrent() + WM_SETTLE_S;
}

static bool usable(uint32_t wid) {
    win_t *w = wm_find_win(wid);
    if (!w || w->minimized) return false;
    return !(w->ws == WS_EVERY && apps_hidden(w->pid));
}

void wm_history(int dir) {
    uint32_t wid = hist_step(&hist, dir, usable);
    win_t *w = wm_find_win(wid);
    if (!w) return;
    wm_set_trigger("hotkey");
    hold_until = CFAbsoluteTimeGetCurrent() + WM_SETTLE_S;
    // If focusing wid fails, a window clicked meanwhile must still be recorded once the hold ends.
    unsigned gen = ++history_gen;
    run_after(WM_SETTLE_S + 0.02, ^{
        if (gen == history_gen) wm_on_focus();
    });
    if (!wm_here(w)) {
        wm_remember_focus(w->ws, wid);
        wm_switch(w->ws);
    } else {
        wm_focus_wid(wid);
    }
}
