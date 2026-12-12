#include "version.h"
#include <ctype.h>
#include <string.h>
#include <strings.h>

static bool parse_part(const char **p, int *out) {
    int n = 0, digits = 0;
    while (isdigit((unsigned char)**p)) {
        if (++digits > VERSION_MAX_DIGITS) return false;
        n = n * 10 + (**p - '0');
        (*p)++;
    }
    *out = n;
    return digits > 0;
}

bool version_parse(const char *s, version_t *out) {
    version_t v;
    if (!parse_part(&s, &v.major) || *s++ != '.') return false;
    if (!parse_part(&s, &v.minor) || *s++ != '.') return false;
    if (!parse_part(&s, &v.patch) || *s) return false;
    *out = v;
    return true;
}

// The value of one header line: the tag URL it must end in, then the version.
static bool tag_version(const char *value, size_t len, version_t *out) {
    static const char tag[] = "/releases/tag/v";
    char buf[128];
    while (len && isspace((unsigned char)value[len - 1])) len--;
    if (len >= sizeof buf) return false;
    memcpy(buf, value, len);
    buf[len] = 0;
    const char *at = strstr(buf, tag);
    return at && version_parse(at + sizeof tag - 1, out);
}

bool version_from_headers(const char *headers, version_t *out) {
    static const char name[] = "location:";
    const char *line = headers;
    while (*line && *line != '\r' && *line != '\n') { // the headers end at the first empty line
        size_t len = strcspn(line, "\r\n");
        if (len > sizeof name - 1 && strncasecmp(line, name, sizeof name - 1) == 0) {
            const char *value = line + sizeof name - 1;
            while (*value == ' ' || *value == '\t') value++;
            return tag_version(value, len - (size_t)(value - line), out);
        }
        line += len;
        line += strspn(line, "\r");
        if (*line == '\n') line++;
    }
    return false;
}

int version_compare(version_t a, version_t b) {
    if (a.major != b.major) return a.major < b.major ? -1 : 1;
    if (a.minor != b.minor) return a.minor < b.minor ? -1 : 1;
    if (a.patch != b.patch) return a.patch < b.patch ? -1 : 1;
    return 0;
}
