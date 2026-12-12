#include "../src/version.h"
#include <stdio.h>
#include <string.h>

static int failed;

static void parses(const char *s, int a, int b, int c) {
    version_t v;
    if (version_parse(s, &v) && v.major == a && v.minor == b && v.patch == c) return;
    printf("FAIL parse \"%s\": want %d.%d.%d\n", s, a, b, c);
    failed = 1;
}

static void rejects(const char *what, const char *s) {
    version_t v;
    if (!version_parse(s, &v)) return;
    printf("FAIL parse accepted %s: \"%s\"\n", what, s);
    failed = 1;
}

static void header(const char *what, const char *h, int a, int b, int c) {
    version_t v;
    if (version_from_headers(h, &v) && v.major == a && v.minor == b && v.patch == c) return;
    printf("FAIL header %s: want %d.%d.%d\n", what, a, b, c);
    failed = 1;
}

static void no_header(const char *what, const char *h) {
    version_t v;
    if (!version_from_headers(h, &v)) return;
    printf("FAIL header accepted %s\n", what);
    failed = 1;
}

static void order(const char *a, const char *b, int sign) {
    version_t x, y;
    if (!version_parse(a, &x) || !version_parse(b, &y)) {
        printf("FAIL order: cannot parse %s or %s\n", a, b);
        failed = 1;
        return;
    }
    int c = version_compare(x, y);
    if ((c > 0) - (c < 0) == sign) return;
    printf("FAIL order %s vs %s: want sign %d, got %d\n", a, b, sign, c);
    failed = 1;
}

int main(void) {
    parses("0.1.13", 0, 1, 13);
    parses("10.20.30", 10, 20, 30);
    parses("0.0.0", 0, 0, 0);
    parses("999999.999999.999999", 999999, 999999, 999999);

    rejects("empty", "");
    rejects("a leading v", "v0.1.13");
    rejects("two parts", "0.1");
    rejects("four parts", "0.1.13.1");
    rejects("an empty part", "0..13");
    rejects("a leading dot", ".1.13");
    rejects("a trailing dot", "0.1.");
    rejects("a letter", "0.1.1a");
    rejects("a plus sign", "+0.1.13");
    rejects("a minus sign", "0.-1.13");
    rejects("a space", "0.1. 13");
    rejects("a trailing newline", "0.1.13\n");
    rejects("a suffix", "0.1.13-rc1");
    rejects("a part of 7 digits", "0.1.1000000");

    const char *tag = "HTTP/2 302 \r\nserver: github.com\r\nlocation: https://github.com/n-seiji/just-desktops/releases/tag/v0.1.13\r\ncache-control: no-cache\r\n\r\n";
    header("with \\r\\n", tag, 0, 1, 13);
    header("mixed-case name", "HTTP/2 302\r\nLocation: https://github.com/x/y/releases/tag/v1.2.3\r\n\r\n", 1, 2, 3);
    header("upper-case name", "HTTP/2 302\nLOCATION: https://github.com/x/y/releases/tag/v1.2.3\n", 1, 2, 3);
    header("last line without a newline", "HTTP/2 302\r\nlocation: https://github.com/x/y/releases/tag/v1.2.3", 1, 2, 3);
    header("no space after the colon", "HTTP/2 302\r\nlocation:https://github.com/x/y/releases/tag/v1.2.3\r\n", 1, 2, 3);
    no_header("a response without location", "HTTP/2 200\r\ncontent-type: text/html\r\n\r\n");
    no_header("an empty response", "");
    no_header("a location that is not a tag url", "HTTP/2 302\r\nlocation: https://github.com/n-seiji/just-desktops/releases\r\n");
    no_header("a tag without v", "HTTP/2 302\r\nlocation: https://github.com/x/y/releases/tag/0.1.13\r\n");
    no_header("a tag that is not a version", "HTTP/2 302\r\nlocation: https://github.com/x/y/releases/tag/vnext\r\n");
    no_header("a version with trailing text", "HTTP/2 302\r\nlocation: https://github.com/x/y/releases/tag/v0.1.13/extra\r\n");
    no_header("the url in another header", "HTTP/2 302\r\nx-location: https://github.com/x/y/releases/tag/v0.1.13\r\n");
    no_header("the url in the body", "HTTP/2 200\r\n\r\nlocation: https://github.com/x/y/releases/tag/v0.1.13\r\n");

    order("0.1.13", "0.1.13", 0);
    order("0.1.9", "0.1.13", -1);
    order("0.1.13", "0.1.9", 1);
    order("0.2.0", "0.1.99", 1);
    order("1.0.0", "0.99.99", 1);
    order("0.1.13", "0.2.0", -1);
    order("1.0.0", "2.0.0", -1);

    puts(failed ? "FAILED" : "ok");
    return failed != 0;
}
