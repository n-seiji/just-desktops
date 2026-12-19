#include "../src/shown.h"
#include <stdio.h>

static int failed;

static void visible(const char *what, double alpha, CGRect r, const CGRect *d, uint32_t nd, bool want) {
    bool got = shown_visible(alpha, r, d, nd);
    if (got == want) return;
    printf("FAIL shown_visible(%s) = %d; want %d\n", what, got, want);
    failed++;
}

static void grace(const char *what, bool listed, bool was, double now, double shown_at, bool want, bool want_was) {
    bool w = was;
    bool got = shown_grace(listed, &w, now, shown_at);
    if (got == want && w == want_was) return;
    printf("FAIL shown_grace(%s) = %d, was_listed %d; want %d, %d\n", what, got, w, want, want_was);
    failed++;
}

static void parked(const char *what, CGPoint p, bool want) {
    bool got = shown_is_parked(p, (park_t){{1919, 1211}, PARK_RIGHT});
    if (got == want) return;
    printf("FAIL shown_is_parked(%s) = %d; want %d\n", what, got, want);
    failed++;
}


static void front(const char *what, double now, double until, uint32_t fresh, uint32_t focused, uint32_t want) {
    uint32_t got = shown_front(now, until, fresh, focused);
    if (got == want) return;
    printf("FAIL shown_front(%s) = %u; want %u\n", what, got, want);
    failed++;
}

static void same_point(const char *what, CGPoint got, CGPoint want) {
    if (got.x == want.x && got.y == want.y) return;
    printf("FAIL %s = {%g,%g}; want {%g,%g}\n", what, got.x, got.y, want.x, want.y);
    failed++;
}

static void missed(const char *what, CGPoint want, CGPoint got, bool expect) {
    bool m = shown_missed(want, got);
    if (m == expect) return;
    printf("FAIL shown_missed(%s) = %d; want %d\n", what, m, expect);
    failed++;
}

static void park_arrangements(void) {
    CGRect a = {{0, 0}, {1920, 1212}}, b = {{1920, 0}, {1280, 1212}};
    CGRect pair[] = {a, b};
    CGSize size = {800, 600};
    park_t park = {0};
    if (shown_is_parked(CGPointZero, park)) {
        printf("FAIL minimized window has no parking corner\n");
        failed++;
    }
    if (!shown_park_point(pair, 1, 0, size, &park) || park.side != PARK_RIGHT) {
        printf("FAIL single display keeps its bottom-right corner\n");
        failed++;
    }
    same_point("single display", park.point, (CGPoint){1919, 1211});
    if (!shown_park_point(pair, 2, 0, size, &park) || park.side != PARK_LEFT ||
        !shown_is_parked((CGPoint){-782, 1170}, park)) {
        printf("FAIL left display must park on its left edge\n");
        failed++;
    }
    same_point("left edge", park.point, (CGPoint){-799, 1211});
    visible("left window hidden", 1, (CGRect){park.point, size}, pair, 2, false);
    if (!shown_park_point(pair, 2, 1, size, &park) || park.side != PARK_RIGHT) {
        printf("FAIL right display must park on its right edge\n");
        failed++;
    }
    same_point("right edge", park.point, (CGPoint){3199, 1211});
    visible("right window hidden", 1, (CGRect){park.point, size}, pair, 2, false);
    CGRect row[] = {{{-1280, 0}, {1280, 1212}}, a, b};
    if (shown_park_point(row, 3, 1, size, &park)) {
        printf("FAIL middle display has no free corner\n");
        failed++;
    }
    CGRect stack[] = {a, {{0, 1212}, {1920, 1080}}};
    if (shown_park_point(stack, 2, 0, size, &park)) {
        printf("FAIL no overlap with the display below\n");
        failed++;
    }
    if (shown_owner((CGRect){{1800, 20}, size}, pair, 2) != 1 ||
        shown_owner((CGRect){{-750, 20}, size}, row, 3) != 0 ||
        shown_owner((CGRect){{100, 20}, size}, row, 3) != 1) {
        printf("FAIL choose the display containing most of the window\n");
        failed++;
    }
    same_point("rearranged display", shown_restore_point((CGPoint){2100, 50}, b, row[0], size),
               (CGPoint){-1100, 50});
}

int main(void) {
    CGRect main_display = {{0, 0}, {1920, 1212}};
    CGRect second = {{1920, 0}, {1280, 800}};
    CGRect both[] = {main_display, second};

    visible("inside", 1, (CGRect){{100, 100}, {800, 600}}, &main_display, 1, true);
    visible("transparent", 0, (CGRect){{100, 100}, {800, 600}}, &main_display, 1, false);
    visible("parked at the corner", 1, (CGRect){{1919, 1211}, {1885, 1192}}, &main_display, 1, false);
    visible("32pt still on the display", 1, (CGRect){{1888, 100}, {800, 600}}, &main_display, 1, true);
    visible("31pt on the display", 1, (CGRect){{1889, 100}, {800, 600}}, &main_display, 1, false);
    visible("small window fully inside", 1, (CGRect){{10, 10}, {10, 10}}, &main_display, 1, true);
    visible("small window half off", 1, (CGRect){{1915, 10}, {10, 10}}, &main_display, 1, false);
    visible("empty window", 1, (CGRect){{10, 10}, {0, 0}}, &main_display, 1, false);
    visible("on the second display", 1, (CGRect){{2000, 100}, {400, 300}}, both, 2, true);
    visible("on the second display only", 1, (CGRect){{2000, 100}, {400, 300}}, &main_display, 1, false);
    visible("no displays", 1, (CGRect){{100, 100}, {800, 600}}, both, 0, false);

    grace("long unparked, listed", true, false, 10, 1, true, true);
    grace("long unparked, not listed", false, true, 10, 1, false, false);
    grace("just unparked, not listed yet", false, true, 1.2, 1, true, true);
    grace("just unparked, not listed and never was", false, false, 1.2, 1, false, false);
    grace("just unparked, listed", true, false, 1.2, 1, true, false);
    grace("exactly at the end of the period", false, true, 0.3, 0, true, true);
    grace("just past the period", false, true, 0.31, 0, false, false);

    front("just focused by us", 5, 5.3, 42, 7, 42);
    front("period over", 5.3, 5.3, 42, 7, 7);
    front("nothing focused by us", 5, 5.3, 0, 7, 7);
    front("nothing focused at all", 6, 5.3, 42, 0, 0);

    parked("the park point", (CGPoint){1919, 1211}, true);
    parked("17pt left of it, as iPhone Mirroring stays", (CGPoint){1902, 1211}, true);
    parked("32pt left of it", (CGPoint){1887, 1211}, true);
    parked("33pt left of it", (CGPoint){1886, 1211}, false);
    parked("where macOS leaves it, 41pt up", (CGPoint){1919, 1170}, true);
    parked("17pt left and 77pt up, as iPhone Mirroring settles", (CGPoint){1902, 1134}, true);
    parked("96pt above it", (CGPoint){1919, 1115}, true);
    parked("97pt above it", (CGPoint){1919, 1114}, false);
    parked("a normal window", (CGPoint){100, 100}, false);
    parked("4pt right of it", (CGPoint){1923, 1211}, true);
    parked("5pt right of it, on a display to the right", (CGPoint){1924, 1211}, false);
    parked("4pt below it", (CGPoint){1919, 1215}, true);
    parked("5pt below it", (CGPoint){1919, 1216}, false);
    parked("past the corner, on a display to the lower right", (CGPoint){2500, 1500}, false);

    same_point("shown_safe_point", shown_safe_point(main_display), (CGPoint){40, 60});
    same_point("shown_safe_point, second display", shown_safe_point(second), (CGPoint){1960, 60});

    CGPoint at = {300, 200}, old = {50, 70}, corner = {1919, 1211};
    CGPoint safe = {40, 60};
    same_point("return: in the corner, has a place", shown_return_point(corner, true, main_display, true, old, 99), old);
    same_point("return: in the corner, fresh, has a place", shown_return_point(corner, true, main_display, true, old, 0.1), old);
    same_point("return: in the corner, no place", shown_return_point(corner, true, main_display, false, old, 99), safe);
    same_point("return: in the corner, no place, fresh", shown_return_point(corner, true, main_display, false, old, 0.1), safe);
    same_point("return: fresh, has a place", shown_return_point(at, false, main_display, true, old, 0.1), old);
    same_point("return: unparked just now", shown_return_point(at, false, main_display, true, old, 0), old);
    same_point("return: exactly FRESH_S", shown_return_point(at, false, main_display, true, old, FRESH_S), old);
    same_point("return: just over FRESH_S", shown_return_point(at, false, main_display, true, old, FRESH_S + 0.001), at);
    same_point("return: long ago", shown_return_point(at, false, main_display, true, old, 99), at);
    same_point("return: fresh, no place", shown_return_point(at, false, main_display, false, old, 0.1), at);
    same_point("return: never unparked", shown_return_point(at, false, main_display, false, old, 1e12), at);
    same_point("return: negative since_shown", shown_return_point(at, false, main_display, true, old, -1), at);

    CGPoint past = {2500, 1500};
    same_point("return: past the corner, on a display to the lower right", shown_return_point(past, false, main_display, true, old, 99), past);
    same_point("return: never unparked, has a place", shown_return_point(at, false, main_display, true, old, 1e12), at);

    missed("same point", (CGPoint){100, 100}, (CGPoint){100, 100}, false);
    missed("1pt off in x", (CGPoint){100, 100}, (CGPoint){101, 100}, false);
    missed("1pt off in x, other way", (CGPoint){100, 100}, (CGPoint){99, 100}, false);
    missed("1.5pt off in x", (CGPoint){100, 100}, (CGPoint){101.5, 100}, true);
    missed("1.5pt off in x, other way", (CGPoint){100, 100}, (CGPoint){98.5, 100}, true);
    missed("1pt off in y", (CGPoint){100, 100}, (CGPoint){100, 101}, false);
    missed("1pt off in y, other way", (CGPoint){100, 100}, (CGPoint){100, 99}, false);
    missed("1.5pt off in y", (CGPoint){100, 100}, (CGPoint){100, 101.5}, true);
    missed("1.5pt off in y, other way", (CGPoint){100, 100}, (CGPoint){100, 98.5}, true);
    missed("40pt up", (CGPoint){100, 1242}, (CGPoint){100, 1202}, true);

    park_arrangements();

    puts(failed ? "FAILED" : "ok");
    return failed != 0;
}
