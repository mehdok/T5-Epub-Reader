#include "layout_module.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static uint8_t guarded_page[LAYOUT_PAGE_BYTES + 2];
static uint8_t other_page[LAYOUT_PAGE_BYTES];

static void test_packed_portrait(void)
{
    uint8_t *page = guarded_page + 1;
    guarded_page[0] = 0x31;
    guarded_page[LAYOUT_PAGE_BYTES + 1] = 0x73;

    assert(layout_page(page, "", 0, NULL) == 0);
    for (size_t i = 0; i < LAYOUT_PAGE_BYTES; ++i) {
        assert(page[i] == 0xff);
    }

    assert(layout_page(page, "A portrait page", 0, "1 / 2") == 15);
    // The logical footer rule at y = 909 maps to the low nibble at native x = 50.
    for (int x = 34; x < LAYOUT_NATIVE_HEIGHT - 34; ++x) {
        size_t index = x * (LAYOUT_NATIVE_WIDTH / 2) + 25;
        assert(page[index] == 0xf8);
    }

    assert(guarded_page[0] == 0x31);
    assert(guarded_page[LAYOUT_PAGE_BYTES + 1] == 0x73);
    assert(layout_page(other_page, "", 0, "1 / 2") == 0);
    assert(memcmp(page, other_page, sizeof(other_page)) != 0);
}

static void test_text_equivalence(void)
{
    uint8_t *page = guarded_page + 1;
    const char *composed = "Caf\xc3\xa9\n\xe2\x80\x9c" "The reader\xe2\x80\x9d";
    const char *decomposed = "Cafe\xcc\x81\r\n\xe2\x80\x9c" "The\t reader\xe2\x80\x9d";
    assert(layout_page(page, composed, 0, NULL) == strlen(composed));
    assert(layout_page(other_page, decomposed, 0, NULL) == strlen(decomposed));
    assert(memcmp(page, other_page, sizeof(other_page)) == 0);

    const char *truncated = "End\xf0\x9f";
    assert(layout_page(page, truncated, 0, NULL) == strlen(truncated));
    assert(layout_page(other_page, "End??", 0, NULL) == strlen("End??"));
    assert(memcmp(page, other_page, sizeof(other_page)) == 0);
}

static void test_page_boundaries(void)
{
    uint8_t *page = guarded_page + 1;
    static const char paragraph[] =
        "\xe2\x80\x9c" "You have time," "\xe2\x80\x9d" " said Ana\xc3\xafs. "
        "It was late in the day \xe2\x80\x94 and the rain had already stopped.\n\n";
    char text[64 * (sizeof(paragraph) - 1) + 1];
    for (size_t i = 0; i < 64; ++i) {
        memcpy(text + i * (sizeof(paragraph) - 1), paragraph, sizeof(paragraph) - 1);
    }
    text[sizeof(text) - 1] = '\0';

    size_t starts[64];
    size_t offset = 0;
    size_t page_count = 0;
    while (text[offset] != '\0') {
        assert(page_count < sizeof(starts) / sizeof(starts[0]));
        starts[page_count++] = offset;
        size_t next = layout_page(NULL, text, offset, NULL);
        assert(next == layout_page(page, text, offset, "Test"));
        assert(next > offset && next < sizeof(text));
        assert(((unsigned char)text[next] & 0xc0) != 0x80);
        offset = next;
    }
    assert(page_count > 2);
    assert(offset == sizeof(text) - 1);

    while (page_count > 0) {
        size_t start = starts[--page_count];
        assert(layout_page(page, text, start, NULL) == offset);
        offset = start;
    }
    assert(offset == 0);
}

static void test_oversized_word(void)
{
    uint8_t *page = guarded_page + 1;
    static const char cluster[] = "e\xcc\x81";
    char word[1400 * (sizeof(cluster) - 1) + 1];
    for (size_t i = 0; i < 1400; ++i) {
        memcpy(word + i * (sizeof(cluster) - 1), cluster, sizeof(cluster) - 1);
    }
    word[sizeof(word) - 1] = '\0';

    size_t first_break = layout_page(page, word, 0, NULL);
    assert(first_break > 0 && first_break < sizeof(word) - 1);
    assert(word[first_break] == 'e');
    assert(first_break == layout_page(NULL, word, 0, NULL));
    assert(layout_page(page, word, first_break, NULL) == sizeof(word) - 1);
}

static void test_battery(void)
{
    uint8_t *page = guarded_page + 1;
    layout_page(page, "Page", 0, "Chapter 1000    Page 12345");
    memcpy(other_page, page, sizeof(other_page));
    const struct { int mv, bars; } cases[] = {
        {4200, 4}, {4150, 4}, {4149, 3}, {4000, 3}, {3820, 3},
        {3700, 2}, {3550, 1}, {3400, 0},
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        layout_battery(page, cases[i].mv);
        for (int bar = 0; bar < 4; ++bar) {
            size_t index = (462 + 5 + bar * 8) * (LAYOUT_NATIVE_WIDTH / 2) + 14;
            assert(page[index] == (bar < cases[i].bars ? 0x00 : 0xff));
        }
        assert(page[462 * (LAYOUT_NATIVE_WIDTH / 2) + 14] == 0);
    }
    layout_battery(page, 0);
    assert(memcmp(page, other_page, sizeof(other_page)) == 0);
    assert(guarded_page[0] == 0x31 && guarded_page[LAYOUT_PAGE_BYTES + 1] == 0x73);
}

int main(void)
{
    test_packed_portrait();
    test_battery();
    test_text_equivalence();
    test_page_boundaries();
    test_oversized_word();
    puts("Layout tests passed");
    return 0;
}
