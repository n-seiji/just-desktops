#pragma once
// Release versions "X.Y.Z": parsing, the tag in curl's headers, and ordering.
#include <stdbool.h>

#define VERSION_MAX_DIGITS 6 // per part, so a part cannot overflow an int

typedef struct {
    int major, minor, patch;
} version_t;

// Strictly "X.Y.Z": three parts of 1 to VERSION_MAX_DIGITS digits, nothing else (no sign, no "v", no spaces).
bool version_parse(const char *s, version_t *out);
// The version in the first `Location:` header of a response (name in any case, lines end in \n or \r\n)
// whose value ends in /releases/tag/vX.Y.Z.
bool version_from_headers(const char *headers, version_t *out);
// Negative, zero or positive as a is older than, equal to or newer than b.
int version_compare(version_t a, version_t b);
