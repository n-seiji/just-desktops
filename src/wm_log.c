#include "wm.h"
#include "wm_priv.h"
#include "apps.h"
#include "shown.h"
#include <os/log.h>
#include <stdio.h>

// The `ws` log: one os_log line for each desktop change and its cause.

static const char *trigger = "start"; // what led to the current wm_on_focus, for the log

// `log show --predicate 'subsystem == "dev.n-seiji.just-desktops"'`; app names and reasons are public,
// window titles never appear.
static void app_name(pid_t pid, char *buf, size_t cap) {
    CFStringRef s = apps_name(pid);
    if (!s || !CFStringGetCString(s, buf, cap, kCFStringEncodingUTF8)) snprintf(buf, cap, "?");
    if (s) CFRelease(s);
}

static os_log_t ws_log(void) {
    static os_log_t l;
    if (!l) l = os_log_create("dev.n-seiji.just-desktops", "ws");
    return l;
}

// What a line says about w besides its desktop: its app, other windows of that app here, ms since input.
static void log_context(const win_t *w, char *app, size_t cap, int *here, long long *idle) {
    app_name(w->pid, app, cap);
    *here = 0;
    for (int i = 0; i < nwins; i++)
        if (&wins[i] != w && wins[i].pid == w->pid && wm_here(&wins[i])) (*here)++;
    double idle_s = CGEventSourceSecondsSinceLastEventType(kCGEventSourceStateCombinedSessionState, kCGAnyInputEventType);
    *idle = (long long)((idle_s < 1e9 ? idle_s : 1e9) * 1000);
}

void wm_log_ws(const win_t *w, int old, const char *reason) {
    char app[128];
    int here;
    long long idle;
    log_context(w, app, sizeof app, &here, &idle);
    os_log(ws_log(), "wid=%u app=%{public}s ws=%d->%d reason=%{public}s trigger=%{public}s cur=%d settling=%d stale=%d same_app_here=%d idle_ms=%lld",
           w->wid, app, old, w->ws, reason, trigger, cur_ws, wm_settling(), wm_is_stale(w->wid), here, idle);
}

void wm_log_recover(const win_t *w) {
    char app[128];
    app_name(w->pid, app, sizeof app);
    os_log(ws_log(), "wid=%u app=%{public}s found parked by a previous run", w->wid, app);
}

void wm_log_rescan(int n) { os_log(ws_log(), "reason=rescan trigger=unlock n=%d", n); }

void wm_log_repark(int n) { os_log(ws_log(), "reason=repark n=%d", n); }

// A parked window that was focused: the desktop it belongs to is unchanged, cur goes from cur_ws to `to`
// (a refocus stays on cur_ws and prints it once).
void wm_log_focus(const win_t *w, const char *reason, int to) {
    char app[128];
    int here;
    long long idle;
    log_context(w, app, sizeof app, &here, &idle);
    bool settling = wm_settling();
    char cur[24];
    if (to == cur_ws) snprintf(cur, sizeof cur, "%d", cur_ws);
    else snprintf(cur, sizeof cur, "%d->%d", cur_ws, to);
    os_log(ws_log(), "wid=%u app=%{public}s ws=%d reason=%{public}s trigger=%{public}s cur=%{public}s settling=%d stale=%d same_app_here=%d idle_ms=%lld",
           w->wid, app, w->ws, reason, trigger, cur, settling, wm_is_stale(w->wid), here, idle);
}

void wm_log_reshow(const win_t *w, CGPoint want, CGPoint got) {
    char app[128];
    app_name(w->pid, app, sizeof app);
    // parked=1: still in the corner, so the first move had not been applied; 0: it was put somewhere else.
    os_log(ws_log(), "wid=%u app=%{public}s reason=reshow want=%d,%d found=%d,%d parked=%d", w->wid, app,
           (int)want.x, (int)want.y, (int)got.x, (int)got.y, shown_is_parked(got, wm_park_display()));
}

void wm_set_trigger(const char *what) { trigger = what; }

const char *wm_trigger(void) { return trigger; }

void wm_log_hide(pid_t pid) {
    char app[128];
    app_name(pid, app, sizeof app);
    os_log(ws_log(), "app=%{public}s reason=hide trigger=%{public}s cur=%d", app, trigger, cur_ws);
}
