#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "epub_rich.h"

static rich_style_t at(rich_document_t *d, const char *text, const char *needle)
{
    const char *p = strstr(text,needle);
    assert(p);
    for (unsigned i = d->count; i; --i)
        if (d->runs[i-1].start <= (size_t)(p-text)) return d->runs[i-1].style;
    abort();
}

int main(int argc, char **argv)
{
    assert(argc == 12);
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
    static epub_contents_t toc;
    assert(epub_contents_load(argv[1], &toc) == ESP_OK && toc.numbered && toc.count == 2);
    assert(toc.entries[1].chapter == 1 && !strcmp(toc.entries[1].label, "Section 2"));
    assert(epub_contents_load(argv[7], &toc) == ESP_OK && !toc.numbered && toc.count == 2);
    assert(!strcmp(toc.entries[1].label, "Two") && toc.entries[1].nested && toc.entries[1].chapter == 1);
    assert(epub_contents_load(argv[8], &toc) == ESP_OK && !toc.numbered && toc.count == 6);
    assert(!strcmp(toc.title, "Wind & Sea") && !strcmp(toc.entries[0].label, "First & last"));
    assert(toc.entries[1].nested && !toc.entries[5].nested && toc.entries[5].chapter == 1);
    assert(epub_read_indexed(argv[8], 0, text, 100000, &toc) == ESP_OK);
    assert(!strcmp(text, "Le café & ice\nHeading\nOne word"));
    assert(toc.entries[1].offset == strlen("Le café & ice\n"));
    assert(toc.entries[2].offset == strlen("Le café & ice\nHeading\nOne "));
    assert(toc.entries[3].offset == UINT32_MAX && toc.entries[4].offset == UINT32_MAX);
    assert(epub_read_indexed(argv[8], 0, text, 5, &toc) == ESP_ERR_INVALID_SIZE);
    assert(toc.entries[1].offset == UINT32_MAX);
    epub_metadata_t meta;
    char *image;
    size_t size;
    assert(epub_metadata_read(argv[1], &meta, &image, &size) == ESP_OK);
    assert(!meta.has_cover && !image && !size && !*meta.title);
    for (int i = 9; i <= 10; ++i) {
        assert(epub_metadata_read(argv[i], &meta, NULL, NULL) == ESP_OK);
        assert(meta.has_cover && !strcmp(meta.title, "Wind & Sea") && !strcmp(meta.author, "Ann & Ben"));
        assert(epub_metadata_read(argv[i], &meta, &image, &size) == ESP_OK);
        assert(size == 6 && !memcmp(image, "sample", size));
        free(image);
    }
    rich_document_t doc = {0};
    assert(epub_read_document(argv[11],0,text,100000,NULL,&doc) == ESP_OK);
    assert(doc.length == strlen(text) && doc.resource_count == 2);
    assert(at(&doc,text,"Title").heading == 2);
    assert(at(&doc,text,"AB").flags == RT_BOLD);
    assert(at(&doc,text,"B C").flags == (RT_BOLD | RT_ITALIC));
    assert(at(&doc,text,"Item").marker == 4 && at(&doc,text,"Next").marker == 5);
    assert(at(&doc,text,"Bullet").marker == -1 && at(&doc,text,"Bullet").indent == 2);
    assert(at(&doc,text,"  first\n\n\tsecond").flags == (RT_CODE | RT_PRE));
    assert(at(&doc,text,"Styled").flags == (RT_BOLD | RT_ITALIC | RT_UNDERLINE));
    assert(at(&doc,text,"Pin").flags == (RT_BOLD | RT_CELL));
    assert(at(&doc,text,"Caption").flags & RT_CAPTION);
    assert(at(&doc,text,"Note").flags & RT_QUOTE);
    assert(!strcmp(doc.resources[0].path,"EPUB/art.png") && doc.resources[0].image);
    unsigned destination;
    assert(epub_resource_chapter(argv[11],doc.resources[1].path,&destination) == ESP_OK);
    assert(destination == 1 && !strcmp(doc.resources[1].fragment,"target"));
    assert(epub_read_document(argv[11],0,text,4,NULL,&doc) == ESP_ERR_INVALID_SIZE && !doc.count);
    epub_document_clear(&doc);
    free(text);
    puts("EPUB fixtures passed");
    return 0;
}
