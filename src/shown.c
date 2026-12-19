#include "shown.h"
#include <math.h>

bool shown_visible(double alpha, CGRect r, const CGRect *displays, uint32_t nd) {
    if (alpha <= 0) return false;
    for (uint32_t k = 0; k < nd; k++) {
        CGRect v = CGRectIntersection(r, displays[k]);
        if (!CGRectIsNull(v) && r.size.width > 0 && r.size.height > 0 &&
            v.size.width >= fmin(r.size.width, 32) && v.size.height >= fmin(r.size.height, 32))
            return true;
    }
    return false;
}

bool shown_grace(bool listed, bool *was_listed, double now, double shown_at) {
    if (now - shown_at > FRESH_S) {
        *was_listed = listed;
        return listed;
    }
    return listed || *was_listed;
}

uint32_t shown_front(double now, double fresh_until, uint32_t fresh_wid, uint32_t focused_wid) {
    return now < fresh_until && fresh_wid ? fresh_wid : focused_wid;
}

uint32_t shown_owner(CGRect window, const CGRect *displays, uint32_t n) {
    uint32_t best = 0;
    CGFloat area = 0;
    for (uint32_t i = 0; i < n; i++) {
        CGRect overlap = CGRectIntersection(window, displays[i]);
        if (CGRectIsEmpty(overlap)) continue;
        CGFloat a = overlap.size.width * overlap.size.height;
        if (a > area || (a == area && CGRectContainsPoint(displays[i], window.origin))) {
            best = i;
            area = a;
        }
    }
    return best;
}

// Apps can leave the window up to 77pt higher and 17pt further in than requested.
#define PARK_INSET 32
#define PARK_RISE 96
#define PARK_OVERSHOOT 4

bool shown_park_point(const CGRect *displays, uint32_t n, uint32_t owner, CGSize size, park_t *out) {
    if (owner >= n || size.width <= 0 || size.height <= 0) return false;
    CGRect d = displays[owner];
    for (int left = 0; left <= 1; left++) {
        CGFloat x = left ? CGRectGetMinX(d) - size.width + 1 : CGRectGetMaxX(d) - 1;
        CGPoint p = CGPointMake(x, CGRectGetMaxY(d) - 1);
        CGRect extent = CGRectInset((CGRect){p, size}, -PARK_INSET, -PARK_RISE);
        bool clear = true;
        for (uint32_t i = 0; i < n; i++) {
            if (!CGRectEqualToRect(d, displays[i]) && CGRectIntersectsRect(extent, displays[i])) {
                clear = false;
                break;
            }
        }
        if (clear) {
            *out = (park_t){p, left ? PARK_LEFT : PARK_RIGHT};
            return true;
        }
    }
    return false;
}

bool shown_is_parked(CGPoint p, park_t park) {
    if (park.side == PARK_NONE) return false;
    CGFloat inset = park.side == PARK_LEFT ? p.x - park.point.x : park.point.x - p.x;
    return inset <= PARK_INSET && inset >= -PARK_OVERSHOOT &&
           p.y >= park.point.y - PARK_RISE && p.y <= park.point.y + PARK_OVERSHOOT;
}

CGPoint shown_restore_point(CGPoint saved, CGRect before, CGRect now, CGSize size) {
    CGPoint p = CGPointMake(now.origin.x + (saved.x - before.origin.x),
                            now.origin.y + (saved.y - before.origin.y));
    if (!CGSizeEqualToSize(before.size, now.size)) {
        p.x = fmax(now.origin.x, fmin(p.x, CGRectGetMaxX(now) - size.width));
        p.y = fmax(now.origin.y, fmin(p.y, CGRectGetMaxY(now) - size.height));
    }
    return p;
}

CGPoint shown_safe_point(CGRect display) {
    return CGPointMake(display.origin.x + 40, display.origin.y + 60);
}

CGPoint shown_return_point(CGPoint read, bool parked, CGRect display, bool has_saved, CGPoint saved, double since_shown) {
    if (parked) return has_saved ? saved : shown_safe_point(display);
    if (has_saved && since_shown >= 0 && since_shown <= FRESH_S) return saved;
    return read;
}

bool shown_missed(CGPoint want, CGPoint got) {
    return fabs(want.x - got.x) > 1 || fabs(want.y - got.y) > 1;
}
