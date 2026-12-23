#include "document_format.h"
#include "book_files.h"
#include <string.h>
#include <strings.h>
#include <stdint.h>

static int hex(unsigned char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

bool book_name_valid(const char *name)
{
    size_t n = strlen(name);
    if (n > BOOK_NAME_BYTES || name[0] == '.' || name[0] == ' ' ||
        !document_name(name) || strpbrk(name, "/\\:*?\"<>|")) return false;
    const unsigned char *p = (const unsigned char *)name;
    while (*p) {
        unsigned c = *p++;
        if (c < 32 || c == 127) return false;
        if (c < 128) continue;
        if (c < 0xc2 || c > 0xf4) return false;
        unsigned count = c < 0xe0 ? 1 : c < 0xf0 ? 2 : 3;
        uint32_t cp = c & (0x3f >> count);
        for (unsigned i = 0; i < count; ++i) {
            if ((*p & 0xc0) != 0x80) return false;
            cp = (cp << 6) | (*p++ & 63);
        }
        if ((count == 2 && cp < 0x800) || (count == 3 && cp < 0x10000) ||
            (cp >= 0xd800 && cp <= 0xdfff) || cp > 0x10ffff) return false;
    }
    return true;
}

bool book_decode_name(const char *encoded, char *out)
{
    size_t len = 0;
    while (*encoded) {
        unsigned char c = *encoded++;
        if (c == '%') {
            if (!encoded[0] || !encoded[1]) return false;
            int a = hex(encoded[0]), b = hex(encoded[1]);
            if (a < 0 || b < 0) return false;
            c = a * 16 + b;
            encoded += 2;
        }
        if (!c || len == BOOK_NAME_BYTES) return false;
        out[len++] = c;
    }
    out[len] = 0;
    return book_name_valid(out);
}
