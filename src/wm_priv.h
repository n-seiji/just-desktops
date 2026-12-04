#pragma once
// What wm.c, wm_focus.c, wm_history.c, wm_log.c, wm_park.c, wm_ui.c and wm_list.c share. Other modules use wm.h.
#include "common.h"
#include <dispatch/dispatch.h>

// The comment on each field says who writes it after wm.c's track sets it up (grep it before adding a writer).
typedef struct {
    AXUIElementRef el; // set by track, released by remove_win_at, both in wm.c
    pid_t pid; // set by track only
    uint32_t wid; // set by track only
    int ws; // set by track; wm_move_focused (wm_focus.c) changes it
    CGPoint saved; // wm_hide (wm_park.c) and track
    bool has_saved; // saved holds a place to return to; wm_hide and track
    bool hidden; // wm_hide and wm_show (wm_park.c), and track for a window found in the corner
    double shown_at; // when wm_show last unparked it; wm_show only
    double parked_at; // when wm_hide last moved it to the corner; wm_hide only
    bool was_listed; // WindowServer listed it the last time we looked; menubar_order in wm_list.c, through shown_grace
    bool minimized;  // kept from the (de)miniaturize notifications: asking a hung app costs a timeout per window; track and ax_cb in wm.c
} win_t;

typedef struct {
    pid_t pid;
    AXUIElementRef el;
    AXObserverRef obs;
    int assign;
    bool nopreview;
} app_t;

extern win_t *wins; // in tracking order: cycling relies on it
extern int nwins;
extern app_t *apps;
extern int napps;
extern int cur_ws;  // the current desktop

static inline bool wm_here(const win_t *w) { return w->ws == cur_ws || w->ws == WS_EVERY; }

static inline void run_after(double seconds, dispatch_block_t block) {
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, seconds * NSEC_PER_SEC), dispatch_get_main_queue(), block);
}

// wm.c: tracked apps and windows
app_t *wm_find_app(pid_t pid);
win_t *wm_find_win(uint32_t wid);
win_t *wm_focused(void); // the window macOS reports as focused, tracked now if it was not

// wm_park.c: moving windows to the corner and back
void wm_hide(win_t *w);
AXError wm_show(win_t *w); // moves it back to its place; the error of the move
// The display windows are parked at the corner of (see shown_park_display); the main display if none is listed.
CGRect wm_park_display(void);

// Whether WindowServer has every window moved at or after `since` where it was sent: the unparked ones out
// of the corner, the parked ones in it. Accessibility reports a move as done at once; the window itself
// follows some tens of ms later. True when WindowServer cannot be asked.
bool wm_in_place(double since);

// Each quiet period, after a desktop change or a close, minimize or quit, in which a call for another desktop
// is ignored (wm_focus.c extends it by as much); wm_history.c holds the history for as long after its own focus change.
#define WM_SETTLE_S 1.5

// wm_focus.c: switching, focus and the hold
void wm_hold_drop(void); // the way out: let the screen go and cancel the polls waiting on the hold
void wm_remember_focus(int ws, uint32_t wid); // wid is the window last used on desktop ws
bool wm_settling(void); // in the quiet period after a change, for the log
bool wm_is_stale(uint32_t wid); // wid is the parked window macOS still reports as focused, for the log

// wm_log.c: the ws log
void wm_log_ws(const win_t *w, int old, const char *reason); // os_log a desktop change (old -1: first tracked)
void wm_log_recover(const win_t *w); // os_log a window found parked by a previous run
void wm_log_rescan(int n); // os_log the look after an unlock, with the number of windows it added
void wm_log_repark(int n); // os_log n parked windows sent to the new corner
void wm_log_reshow(const win_t *w, CGPoint want, CGPoint got); // os_log an unparked window that was not where it was sent
void wm_log_focus(const win_t *w, const char *reason, int to); // os_log a parked window that was focused: cur goes from cur_ws to `to`
void wm_log_hide(pid_t pid); // os_log an app hidden with its desktop
const char *wm_trigger(void); // what wm_set_trigger last said, for the callers that pass it on

// wm_history.c: the focus history
void wm_history_visit(uint32_t wid); // the focused window is on this desktop: record it unless a ⌥[ or ⌥Tab is under way

// wm_ui.c: the focus ring and the menu bar
void wm_ui_draw(win_t *w); // the ring and the menu bar for w, the window the caller knows has the focus
void wm_ui_menubar_now(void); // the menu bar for the focused window, if it is up
void wm_refresh_menubar_later(void); // again once WindowServer lists the windows just shown or focused
void wm_mark_fresh(uint32_t wid, double now); // the menu bar prefers wid to macOS's lagging focus for a moment

// wm_list.c: window lists and the menu bar's rows
bool wm_mission_control_up(void);
// The switchable windows of this desktop for the menu bar: pids and wids hold JD_MENUBAR_WINS. The first
// *shown_n get a slot, the next *over are behind the "+k" one, and *hash tells that set apart (see order.h).
void wm_menubar_rows(pid_t *pids, uint32_t *wids, int *shown_n, int *over, uint32_t *hash);
