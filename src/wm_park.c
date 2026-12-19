#include "wm.h"
#include "wm_priv.h"
#include "apps.h"
#include "ax.h"
#include <os/log.h>
#include <stdlib.h>

#define MAX_DISPLAYS 8
typedef struct {
    CGDirectDisplayID ids[MAX_DISPLAYS];
    CGRect bounds[MAX_DISPLAYS];
    uint32_t n;
} layout_t;

// Include sleeping displays so waking one cannot expose a parked window.
static layout_t layout(void) {
    layout_t d = {0};
    if (CGGetOnlineDisplayList(MAX_DISPLAYS, d.ids, &d.n) != kCGErrorSuccess || !d.n) {
        d.ids[0] = CGMainDisplayID();
        d.n = 1;
    }
    for (uint32_t i = 0; i < d.n; i++) d.bounds[i] = CGDisplayBounds(d.ids[i]);
    return d;
}

static uint32_t home_index(const win_t *w, const layout_t *d) {
    for (uint32_t i = 0; i < d->n; i++)
        if (d->ids[i] == w->display) return i;
    return 0;
}

static bool frame_of(const win_t *w, CGRect *r) {
    return ax_value(w->el, kAXPositionAttribute, kAXValueTypeCGPoint, &r->origin) &&
           ax_value(w->el, kAXSizeAttribute, kAXValueTypeCGSize, &r->size) && !CGRectIsEmpty(*r);
}

static bool shutting_down; // wm_restore_all is running: no Accessibility call may wait long

// Some apps animate a move while AXEnhancedUserInterface is on (Chrome, once an assistive app such
// as a password manager turns it on), so a parked window would slide into the corner on screen.
// While quitting the toggle is skipped: it is three more calls to an app that may be hung, and a timed-out
// restore of the flag would leave it off.
static AXError move(win_t *w, CGPoint p) {
    app_t *a = wm_find_app(w->pid);
    bool eui = !shutting_down && a && ax_bool(a->el, CFSTR("AXEnhancedUserInterface"));
    if (eui) AXUIElementSetAttributeValue(a->el, CFSTR("AXEnhancedUserInterface"), kCFBooleanFalse);
    AXError err = ax_set_position(w->el, p);
    if (eui) AXUIElementSetAttributeValue(a->el, CFSTR("AXEnhancedUserInterface"), kCFBooleanTrue);
    return err;
}

void wm_recover(win_t *w) {
    CGRect r;
    if (!frame_of(w, &r)) return;
    layout_t d = layout();
    for (uint32_t i = 0; i < d.n; i++) {
        park_t park;
        if (!shown_park_point(d.bounds, d.n, i, r.size, &park) || !shown_is_parked(r.origin, park)) continue;
        w->display = d.ids[i];
        w->home = d.bounds[i];
        w->saved = shown_safe_point(w->home);
        w->size = r.size;
        w->park = park;
        w->hidden = true;
        if (wm_here(w)) wm_show(w);
        wm_log_recover(w);
        return;
    }
}

static AXError park_window(win_t *w, const layout_t *d, uint32_t i) {
    AXError err;
    if (shown_park_point(d->bounds, d->n, i, w->size, &w->park)) {
        err = move(w, w->park.point);
        if (err == kAXErrorSuccess) w->parked_at = CFAbsoluteTimeGetCurrent();
    } else {
        // A display surrounded by others has no safe corner. Never undo a user's minimization.
        w->park = (park_t){0};
        CFTypeRef value = NULL;
        err = AXUIElementCopyAttributeValue(w->el, kAXMinimizedAttribute, &value);
        if (err != kAXErrorSuccess || !value || CFGetTypeID(value) != CFBooleanGetTypeID()) {
            if (value) CFRelease(value);
            os_log_error(OS_LOG_DEFAULT, "Cannot read minimized state of window %u: %d", w->wid, err);
            return err == kAXErrorSuccess ? kAXErrorFailure : err;
        }
        w->minimized = CFBooleanGetValue(value);
        CFRelease(value);
        if (w->minimized) return kAXErrorSuccess;
        err = AXUIElementSetAttributeValue(w->el, kAXMinimizedAttribute, kCFBooleanTrue);
        if (err == kAXErrorSuccess) {
            w->auto_minimized = true;
            w->minimized = true;
        }
    }
    if (err != kAXErrorSuccess) os_log_error(OS_LOG_DEFAULT, "Cannot hide window %u: %d", w->wid, err);
    return err;
}

void wm_hide(win_t *w) {
    CGRect r;
    if (w->hidden || !frame_of(w, &r)) return;
    layout_t d = layout();
    double elapsed = CFAbsoluteTimeGetCurrent() - w->shown_at;
    bool parked = w->display && shown_is_parked(r.origin, w->park);
    CGPoint saved = shown_return_point(r.origin, parked, w->home, w->display != 0, w->saved, elapsed);
    uint32_t i = shown_owner((CGRect){saved, r.size}, d.bounds, d.n);
    w->display = d.ids[i];
    w->home = d.bounds[i];
    w->saved = saved;
    w->size = r.size;
    if (parked) {
        w->hidden = true;
        return;
    }
    AXError err = park_window(w, &d, i);
    // A timed-out app can still apply the move after the switch.
    w->hidden = err == kAXErrorSuccess || (err == kAXErrorCannotComplete && w->park.side != PARK_NONE);
}

// macOS and apps adjust a position they are asked for (the park point ends up 41pt higher, or more), and may not
// have applied it yet: read it back once and ask again if it is elsewhere. Not while quitting, with its
// short budget.
static void recheck_position(win_t *w) {
    CGPoint got;
    if (shutting_down || !ax_value(w->el, kAXPositionAttribute, kAXValueTypeCGPoint, &got)) return;
    if (!shown_missed(w->saved, got)) return;
    wm_log_reshow(w, w->saved, got);
    move(w, w->saved);
}

// A window whose move failed counts as shown all the same: a busy app may still apply it late, and it must
// then be parked again. One that stayed in the corner keeps its place the next time it is parked (wm_hide).
AXError wm_show(win_t *w) {
    if (!w->hidden) return kAXErrorSuccess;
    layout_t d = layout();
    uint32_t i = home_index(w, &d);
    w->saved = shown_restore_point(w->saved, w->home, d.bounds[i], w->size);
    w->display = d.ids[i];
    w->home = d.bounds[i];
    if (w->auto_minimized) {
        AXError restore = AXUIElementSetAttributeValue(w->el, kAXMinimizedAttribute, kCFBooleanFalse);
        if (restore != kAXErrorSuccess) {
            os_log_error(OS_LOG_DEFAULT, "Cannot restore window %u: %d", w->wid, restore);
            return restore;
        }
        w->auto_minimized = false;
        w->minimized = false;
    }
    AXError err = move(w, w->saved);
    if (err == kAXErrorSuccess) recheck_position(w);
    w->hidden = false;
    w->shown_at = CFAbsoluteTimeGetCurrent();
    return err;
}

bool wm_in_place(double since) {
    const void **ids = malloc(sizeof *ids * (nwins ? nwins : 1));
    if (!ids) return true;
    CFIndex n = 0;
    for (int i = 0; i < nwins; i++) {
        const win_t *w = &wins[i];
        bool came = wm_here(w) && !w->hidden && w->shown_at >= since;
        bool went = w->hidden && w->parked_at >= since;
        // The array holds the ids themselves, as pointer-sized values with no callbacks.
        if ((came || went) && !w->minimized && !apps_hidden(w->pid)) ids[n++] = (const void *)(uintptr_t)w->wid;
    }
    CFArrayRef want = n ? CFArrayCreate(kCFAllocatorDefault, ids, n, NULL) : NULL;
    free(ids);
    CFArrayRef info = want ? CGWindowListCreateDescriptionFromArray(want) : NULL;
    if (want) CFRelease(want);
    if (!info) return true;
    bool ok = true;
    for (CFIndex i = 0; ok && i < CFArrayGetCount(info); i++) {
        CFDictionaryRef d = CFArrayGetValueAtIndex(info, i);
        CFNumberRef num = CFDictionaryGetValue(d, kCGWindowNumber);
        CFDictionaryRef b = CFDictionaryGetValue(d, kCGWindowBounds);
        CGRect r;
        int64_t id = 0;
        if (!num || !b || !CFNumberGetValue(num, kCFNumberSInt64Type, &id) || !CGRectMakeWithDictionaryRepresentation(b, &r)) continue;
        const win_t *w = wm_find_win((uint32_t)id);
        if (w) ok = shown_is_parked(r.origin, w->park) == w->hidden;
    }
    CFRelease(info);
    return ok;
}

// The app of window i did not answer: its later windows are skipped, or each would wait out its own timeout.
static void skip_rest_of_app(bool *hung, int i) {
    for (int j = i + 1; j < nwins; j++)
        if (wins[j].pid == wins[i].pid) hung[j] = true;
}

// The displays changed, so the park corner may have moved: parked windows go to the new one. Their
// places to return to are kept.
// It also runs when nothing moved (a wake, another display's resolution), so a window still in the corner is
// left alone, and an app that timed out is not asked again: each call can block for a second.
void wm_displays_changed(void) {
    if (shutting_down) return;
    layout_t d = layout();
    int n = 0;
    bool *hung = calloc(nwins + 1, 1);
    for (int i = 0; i < nwins; i++) {
        win_t *w = &wins[i];
        CGPoint p;
        if (!w->hidden || (hung && hung[i])) continue;
        if (w->auto_minimized) continue;
        uint32_t index = home_index(w, &d);
        park_t target;
        if (shown_park_point(d.bounds, d.n, index, w->size, &target) &&
            ax_value(w->el, kAXPositionAttribute, kAXValueTypeCGPoint, &p) && shown_is_parked(p, target)) {
            w->park = target;
            continue;
        }
        AXError err = park_window(w, &d, index);
        if (err == kAXErrorSuccess) n++;
        if (err == kAXErrorCannotComplete && hung) skip_rest_of_app(hung, i);
    }
    free(hung);
    if (n) wm_log_repark(n);
}

// The way out: a hung app must not hold up quitting or logging out, so the whole walk has a deadline
// and every Accessibility call a short timeout.
#define RESTORE_S 2.5
#define RESTORE_AX_S 0.25

void wm_restore_all(void) {
    shutting_down = true;
    wm_hold_drop();
    double end = CFAbsoluteTimeGetCurrent() + RESTORE_S;
    bool *hung = calloc(nwins + 1, 1); // per window: its app already timed out, so the rest of its windows are left
    for (int i = 0; i < nwins; i++) {
        win_t *w = &wins[i];
        if (!w->hidden || (hung && hung[i])) continue;
        if (CFAbsoluteTimeGetCurrent() >= end) break;
        if (!apps_alive(w->pid)) continue;
        app_t *a = wm_find_app(w->pid);
        if (a) AXUIElementSetMessagingTimeout(a->el, RESTORE_AX_S);
        AXUIElementSetMessagingTimeout(w->el, RESTORE_AX_S);
        if (wm_show(w) == kAXErrorCannotComplete && hung) skip_rest_of_app(hung, i);
    }
    free(hung);
}
