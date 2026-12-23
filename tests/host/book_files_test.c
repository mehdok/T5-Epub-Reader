#include "book_files.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    char name[BOOK_NAME_BYTES + 1];
    assert(book_decode_name("A%20caf%C3%A9%20%26%20B.EPUB", name));
    assert(!strcmp(name, "A café & B.EPUB"));
    assert(book_decode_name("100%25%20%2B%20more.epub", name));
    assert(!strcmp(name, "100% + more.epub"));
    assert(book_decode_name("A%20book.EPB",name));
    assert(!book_decode_name("raw.pdf",name));
    assert(!book_decode_name("..%2Fescape.epb",name));
    const char *invalid[] = {"", "x", "book.epub.zip", "a%00.epub", "a%2fb.epub",
        "..%5Cbook.epub", ".hidden.epub", " bad.epub", "foo%3A.epub", "a%0Ab.epub",
        "a.epub%", "%0", "%zz.epub", "%C0%AF.epub", "%ED%A0%80.epub",
        "%F4%90%80%80.epub", "%E0%80%AE.epub", "%FE.epub", "b%09.epub"};
    for (size_t i = 0; i < sizeof(invalid)/sizeof(*invalid); ++i)
        assert(!book_decode_name(invalid[i], name));
    char long_name[BOOK_NAME_BYTES + 2];
    memset(long_name, 'a', sizeof(long_name));
    strcpy(long_name + BOOK_NAME_BYTES - 4, ".epub");
    assert(!book_decode_name(long_name, name));
    assert(book_decode_name(long_name + 1, name));
    puts("Web filename tests passed");
}
