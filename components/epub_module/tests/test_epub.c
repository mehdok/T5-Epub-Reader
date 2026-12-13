#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "epub_module.h"

int main(int argc, char **argv)
{
    assert(argc == 7);
    for (int i = 1; i < 3; ++i) {
        char text[100];
        assert(epub_read_chapter(argv[i], 0, text, sizeof(text)) == ESP_OK);
        assert(strcmp(text, "Chapter 1\nHello beautiful world & friends!\nYes — café.\nA < B") == 0);
        assert(epub_read_chapter(argv[i], 0, text, 5) == ESP_ERR_INVALID_SIZE);
        assert(text[0] == 0);
        assert(epub_read_chapter(argv[i], 1, text, sizeof(text)) == ESP_OK);
        assert(strcmp(text, "Second A&B chapter.") == 0);
        assert(epub_read_chapter(argv[i], 2, text, sizeof(text)) == ESP_ERR_NOT_FOUND);
        assert(text[0] == 0);
        assert(epub_read_chapter(argv[i], 1000, text, sizeof(text)) == ESP_ERR_NOT_FOUND);
    }

    char *text = malloc(100000);
    assert(text != NULL);
    assert(epub_read_chapter(argv[3], 0, text, 100000) == ESP_OK);
    assert(strlen(text) == 65536 && text[0] == 'M');
    assert(epub_read_chapter(argv[4], 0, text, 100000) == ESP_ERR_INVALID_CRC);
    assert(epub_read_chapter(argv[5], 0, text, 100000) == ESP_ERR_INVALID_RESPONSE);
    assert(epub_read_chapter(argv[6], 0, text, 100000) == ESP_ERR_INVALID_RESPONSE);
    free(text);
    puts("EPUB fixtures passed");
    return 0;
}
