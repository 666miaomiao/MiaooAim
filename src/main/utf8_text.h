#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

/* Stop at invalid, incomplete, overlong or surrogate Unicode sequences. */
static inline size_t utf8_text_prefix(const char *s, size_t max_bytes)
{
    if (!s) return 0;
    size_t used = 0;
    while (used < max_bytes && s[used]) {
        const unsigned char *p = (const unsigned char *)s + used;
        size_t n;
        if (p[0] < 0x80) n = 1;
        else if (p[0] >= 0xc2 && p[0] <= 0xdf) n = 2;
        else if (p[0] >= 0xe0 && p[0] <= 0xef) n = 3;
        else if (p[0] >= 0xf0 && p[0] <= 0xf4) n = 4;
        else break;
        if (n > max_bytes - used) break;
        bool valid = true;
        for (size_t i = 1; i < n; ++i) {
            if (p[i] < 0x80 || p[i] > 0xbf) { valid = false; break; }
        }
        if (!valid || (p[0] == 0xe0 && p[1] < 0xa0) ||
            (p[0] == 0xed && p[1] >= 0xa0) ||
            (p[0] == 0xf0 && p[1] < 0x90) ||
            (p[0] == 0xf4 && p[1] >= 0x90)) break;
        used += n;
    }
    return used;
}

static inline bool utf8_text_fits(const char *s, size_t capacity)
{
    return s && capacity && s[utf8_text_prefix(s, capacity - 1)] == '\0';
}

static inline void utf8_text_repair(char *s, size_t capacity)
{
    if (capacity) s[utf8_text_prefix(s, capacity - 1)] = '\0';
}

/* cJSON exposes strings as NUL-terminated pointers. Reject a decoded U+0000
 * while allowing a literal backslash followed by the five characters u0000. */
static inline bool utf8_json_has_nul(const char *s)
{
    while (*s) {
        if (*s++ != '\\') continue;
        if (strncmp(s, "u0000", 5) == 0) return true;
        if (*s) ++s;
    }
    return false;
}
