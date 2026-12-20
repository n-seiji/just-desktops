#include "hotkey.h"
#include "config.h"
#include "keyrules.h"
#include "switcher.h"
#include "wm.h"
#include <dispatch/dispatch.h>

// Hotkeys, with ⌥ standing for the base modifier (`modifier` in config: opt, cmd or ctrl; default opt):
//   ⌥<key>   switch to the desktop bound to the key (`keys` in config, default 1 2 3 q w e)
//   ⌥⇧<key>  move focused window to that desktop
//   ⌥[ / ⌥]  back / forward through the last HIST_MAX focused windows, across desktops
//   ⌥Tab / ⌥⇧Tab  open the window switcher / move the selection; releasing ⌥ commits, Esc cancels
//                 (`switcher = off`: no panel, each Tab focuses the next window at once). ⌥<key> while it is open closes it first.
// Only the base modifier (plus Shift) may be down; any other extra modifier lets the key through.

static CFMachPortRef tap;
static CGEventFlags base; // the configured base modifier
static int64_t keys[JD_MAX_WS]; // the desktop keys, config_key(i) for each desktop
static int nkeys;
static key_state_t st;
static CFMachPortRef click_tap;
static double last_click;

double hotkey_last_call_key(void) { return st.last_call_key; }
double hotkey_last_quick_key(void) { return st.last_quick_key; }

double hotkey_last_click(void) {
    if (click_tap) return last_click;
    double ago = CGEventSourceSecondsSinceLastEventType(kCGEventSourceStateHIDSystemState, kCGEventLeftMouseDown);
    double rago = CGEventSourceSecondsSinceLastEventType(kCGEventSourceStateHIDSystemState, kCGEventRightMouseDown);
    if (rago < ago) ago = rago;
    return ago > 0 && ago < 1e9 ? CFAbsoluteTimeGetCurrent() - ago : 0;
}

static void apply(key_decision_t d, const char *bundle) {
    if (d.cancel) dispatch_async(dispatch_get_main_queue(), ^{ switcher_cancel(); });
    int arg = d.arg;
    switch (d.action) {
    case KEY_ACT_NONE:
        break;
    case KEY_ACT_COMMIT:
        dispatch_async(dispatch_get_main_queue(), ^{ switcher_commit(); });
        break;
    case KEY_ACT_STEP:
        dispatch_async(dispatch_get_main_queue(), ^{
            switcher_step(arg);
            st.step_pending = false;
        });
        break;
    case KEY_ACT_SWITCH:
        dispatch_async(dispatch_get_main_queue(), ^{
            if (arg == wm_current()) {
                wm_dismiss_every();
            } else {
                wm_set_trigger("hotkey");
                wm_switch(arg);
            }
        });
        break;
    case KEY_ACT_APP:
        dispatch_async(dispatch_get_main_queue(), ^{
            if (wm_current() == arg) wm_focus_app(bundle);
        });
        break;
    case KEY_ACT_MOVE:
        dispatch_async(dispatch_get_main_queue(), ^{ wm_move_focused(arg); });
        break;
    case KEY_ACT_HISTORY:
        dispatch_async(dispatch_get_main_queue(), ^{ wm_history(arg); });
        break;
    }
}

static CGEventRef on_key(CGEventTapProxy proxy, CGEventType type, CGEventRef ev, void *ctx) {
    (void)proxy; (void)ctx;
    key_event_t e = {0};
    switch (type) {
    case kCGEventTapDisabledByTimeout:
    case kCGEventTapDisabledByUserInput:
        CGEventTapEnable(tap, true);
        e.type = KEYEV_TAP_OFF;
        e.flags = CGEventSourceFlagsState(kCGEventSourceStateCombinedSessionState);
        break;
    case kCGEventFlagsChanged:
        e.type = KEYEV_FLAGS;
        e.flags = CGEventGetFlags(ev);
        break;
    case kCGEventKeyDown:
        e.type = KEYEV_DOWN;
        e.key = CGEventGetIntegerValueField(ev, kCGKeyboardEventKeycode);
        e.repeat = CGEventGetIntegerValueField(ev, kCGKeyboardEventAutorepeat) != 0;
        e.flags = CGEventGetFlags(ev);
        // The tap sees every key typed: no clock is read for a held key that is not Tab.
        if (!e.repeat) e.now_abs = CFAbsoluteTimeGetCurrent();
        if (e.key == KEYRULES_KEY_TAB) e.now_ns = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
        break;
    default:
        return ev;
    }
    const char *bundle = st.prefix_ws && e.type == KEYEV_DOWN ? config_app_key(e.key) : NULL;
    key_decision_t d = keyrules_decide(&st, &e, base, keys, nkeys, bundle != NULL);
    apply(d, bundle);
    return d.swallow ? NULL : ev;
}

// Listen-only, so a main thread blocked in an Accessibility call never holds up a click.
static CGEventRef on_click(CGEventTapProxy proxy, CGEventType type, CGEventRef ev, void *ctx) {
    (void)proxy; (void)ctx;
    if (type == kCGEventTapDisabledByTimeout || type == kCGEventTapDisabledByUserInput) CGEventTapEnable(click_tap, true);
    else last_click = CFAbsoluteTimeGetCurrent();
    return ev;
}

static void add_click_tap(void) {
    click_tap = CGEventTapCreate(kCGSessionEventTap, kCGHeadInsertEventTap, kCGEventTapOptionListenOnly,
                                 CGEventMaskBit(kCGEventLeftMouseDown) | CGEventMaskBit(kCGEventRightMouseDown), on_click, NULL);
    if (!click_tap) {
        fprintf(stderr, "just-desktops: could not create the click tap; clicks are timed by the system's 0.5 s counter\n");
        return;
    }
    CFRunLoopSourceRef src = CFMachPortCreateRunLoopSource(NULL, click_tap, 0);
    CFRunLoopAddSource(CFRunLoopGetMain(), src, kCFRunLoopCommonModes); // also while a menu bar menu is tracking
    CFRelease(src);
    CGEventTapEnable(click_tap, true);
}

bool hotkey_init(void) {
    base = config_modifier();
    nkeys = config_workspaces();
    for (int i = 0; i < nkeys; i++) keys[i] = config_key(i);
    tap = CGEventTapCreate(kCGSessionEventTap, kCGHeadInsertEventTap, kCGEventTapOptionDefault,
                           CGEventMaskBit(kCGEventKeyDown) | CGEventMaskBit(kCGEventFlagsChanged), on_key, NULL);
    if (!tap) return false;
    CFRunLoopSourceRef src = CFMachPortCreateRunLoopSource(NULL, tap, 0);
    CFRunLoopAddSource(CFRunLoopGetMain(), src, kCFRunLoopCommonModes); // also while a dialog or a menu bar menu is open
    CFRelease(src);
    CGEventTapEnable(tap, true);
    add_click_tap();
    return true;
}
