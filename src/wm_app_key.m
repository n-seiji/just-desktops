#import <AppKit/AppKit.h>
#include "wm.h"
#include "wm_priv.h"
#include "config.h"
#include "select.h"
#include "skylight.h"
#include "swkit.h"

static void notice(NSString *message) {
    static uint32_t wid;
    static CGContextRef ctx;
    static unsigned generation;
    unsigned current = ++generation;
    int cid = SLSMainConnectionID();
    sw_close_window(cid, &wid, &ctx);
    CGRect screen = CGDisplayBounds(CGMainDisplayID());
    CGSize size = CGSizeMake(360, 48);
    CGPoint at = CGPointMake(CGRectGetMidX(screen) - size.width / 2, CGRectGetMidY(screen) - size.height / 2);
    const CGFloat radius = 12;
    wid = sw_window(cid, at, size, radius, 2, &ctx);
    CTFontRef font = sw_font(15);
    if (!ctx || !font) {
        fprintf(stderr, "just-desktops: %s\n", message.UTF8String);
        if (font) CFRelease(font);
        sw_close_window(cid, &wid, &ctx);
        return;
    }
    const palette_t *pal = sw_palette();
    sw_begin(ctx, size);
    CGRect bounds = {CGPointZero, size};
    sw_fill_rrect(ctx, bounds, radius, pal->tint, pal->tint_a);
    sw_edge_rrect(ctx, bounds, radius, pal);
    CTLineRef line = sw_fit(font, (__bridge CFStringRef)message, pal->title, size.width - 32, kCTLineTruncationEnd);
    CFRelease(font);
    CGFloat width = CTLineGetTypographicBounds(line, NULL, NULL, NULL);
    sw_put(ctx, line, (size.width - width) / 2, size.height / 2);
    sw_finish(ctx);
    SLSOrderWindow(cid, wid, 1, 0);
    run_after(1.5, ^{
        if (current == generation) sw_close_window(cid, &wid, &ctx);
    });
}

static id attribute(id element, CFStringRef key, CFTypeID type) {
    if (!element || CFGetTypeID((__bridge CFTypeRef)element) != AXUIElementGetTypeID()) return nil;
    CFTypeRef value = NULL;
    if (AXUIElementCopyAttributeValue((__bridge AXUIElementRef)element, key, &value) != kAXErrorSuccess || !value)
        return nil;
    if (CFGetTypeID(value) != type) {
        CFRelease(value);
        return nil;
    }
    return CFBridgingRelease(value);
}

static NSArray *children(id element) {
    return attribute(element, kAXChildrenAttribute, CFArrayGetTypeID());
}

// Cmd-N may compose mail or create a document. Ask only for an explicit New Window command.
static bool new_window(pid_t pid) {
    id app = CFBridgingRelease(AXUIElementCreateApplication(pid));
    AXUIElementSetMessagingTimeout((__bridge AXUIElementRef)app, 0.25);
    id bar = attribute(app, kAXMenuBarAttribute, AXUIElementGetTypeID());
    for (id menu in children(bar)) {
        NSString *name = attribute(menu, kAXTitleAttribute, CFStringGetTypeID());
        if (![name isEqual:@"File"] && ![name isEqual:@"ファイル"]) continue;
        for (id item in children(children(menu).firstObject)) {
            NSString *title = attribute(item, kAXTitleAttribute, CFStringGetTypeID());
            if ([@[@"New Window", @"新規ウインドウ", @"新規ウィンドウ", @"新しいウィンドウ"] containsObject:title])
                return AXUIElementPerformAction((__bridge AXUIElementRef)item, kAXPressAction) == kAXErrorSuccess;
        }
    }
    return false;
}

static void missing(NSString *bundle, NSRunningApplication *app) {
    NSWorkspace *workspace = NSWorkspace.sharedWorkspace;
    NSURL *url = [workspace URLForApplicationWithBundleIdentifier:bundle];
    NSString *name = app.localizedName ?: url.lastPathComponent.stringByDeletingPathExtension ?: bundle;
    int pin = config_assign(bundle.UTF8String);
    if (!config_prefix_new() || (pin > 0 && pin != cur_ws)) {
        notice([NSString stringWithFormat:@"No %@ window on Desktop %d", name, cur_ws]);
    } else if (app) {
        if (!new_window(app.processIdentifier))
            notice([NSString stringWithFormat:@"Could not open a new %@ window", name]);
    } else if (!url) {
        notice([NSString stringWithFormat:@"App not found: %@", name]);
    } else {
        [workspace openApplicationAtURL:url configuration:NSWorkspaceOpenConfiguration.configuration
                      completionHandler:^(NSRunningApplication *opened, NSError *error) {
            if (!opened) dispatch_async(dispatch_get_main_queue(), ^{
                notice(error.localizedDescription ?: @"Could not open app");
            });
        }];
    }
}

void wm_focus_app(const char *bundle) {
    @autoreleasepool {
        NSString *identifier = [NSString stringWithUTF8String:bundle];
        NSArray<NSRunningApplication *> *running = [NSRunningApplication runningApplicationsWithBundleIdentifier:identifier];
        app_choice_t choice = {0};
        for (NSRunningApplication *app in running) {
            for (int i = 0; i < nwins; i++) {
                const win_t *w = &wins[i];
                if (w->pid != app.processIdentifier) continue;
                choice = sel_app(choice, w->wid, w->used, wm_here(w) && !w->hidden, w->minimized);
            }
        }
        win_t *w = wm_find_win(choice.wid);
        if (!w) {
            missing(identifier, running.firstObject);
            return;
        }
        if (w->minimized) {
            if (AXUIElementSetAttributeValue(w->el, kAXMinimizedAttribute, kCFBooleanFalse) != kAXErrorSuccess) {
                notice(@"Could not restore the minimized window");
                return;
            }
            w->minimized = false;
        }
        wm_settle();
        wm_set_trigger("hotkey");
        wm_focus_wid(choice.wid);
    }
}
