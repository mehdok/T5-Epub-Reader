#include "app_reader.h"
#include "epub_rich.h"
#include "library_manager.h"
#include "layout_module.h"
#include "rich_layout.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *path;
static char text[512*1024];
static uint8_t page[LAYOUT_PAGE_BYTES], other[LAYOUT_PAGE_BYTES], *raster;
static unsigned images, failures, pages;
static const reading_style_t defaults = READING_DEFAULTS;
unsigned settings_saved_chapter(const char *p) { (void)p; return 0; }

static rich_bitmap_t image(rich_resource_t *item, bool paint)
{
    if (!paint) library_figure(path,item,false);
    else {
        free(raster);
        raster = library_figure(path,item,true);
        ++images;
        if (!raster) ++failures;
    }
    return (rich_bitmap_t){paint ? raster : NULL,item->width,item->height};
}

static void export_page(const char *dir, unsigned chapter, unsigned number)
{
    char name[1024];
    snprintf(name,sizeof(name),"%s/%03u-%03u.raw",dir,chapter,number);
    FILE *f = fopen(name,"wb");
    assert(f && fwrite(page,1,sizeof(page),f) == sizeof(page) && fclose(f)==0);
}

static void walk(const char *dir)
{
    rich_document_t doc = {0};
    unsigned chapter = 0, resources = 0;
    for (;; ++chapter) {
        esp_err_t err = epub_read_document(path,chapter,text,sizeof(text),NULL,&doc);
        if (err == ESP_ERR_NOT_FOUND) break;
        if (err != ESP_OK) fprintf(stderr,"Chapter %u failed (%d)\n",chapter,err);
        assert(err == ESP_OK && doc.length == strlen(text));
        for (unsigned i=0; i<doc.resource_count; ++i) resources += doc.resources[i].image;
        unsigned n = 0;
        for (unsigned pos=0; pos<doc.length; ++n) {
            unsigned next = layout_document_page(NULL,text,pos,NULL,defaults,&doc,image);
            assert(next > pos && next <= doc.length && n < 8192);
            char footer[48];
            snprintf(footer,sizeof(footer),"Chapter %u    Page %u",chapter+1,n+1);
            assert(layout_document_page(page,text,pos,footer,defaults,&doc,image) == next);
            if (dir && chapter<12 && n<32) export_page(dir,chapter,n);
            if (!n || !dir) {
                reading_style_t binary = READING_DEFAULTS;
                binary[TYPE_INK] = 2;
                assert(layout_document_page(other,text,pos,footer,binary,&doc,image)==next);
                for (unsigned i=0; i<sizeof(other); ++i)
                    assert(other[i]==0 || other[i]==15 || other[i]==240 || other[i]==255);
            }
            pos = next;
            ++pages;
        }
    }
    printf("%u chapters, %u pages, %u image references, %u image draws, %u fallbacks\n",
           chapter,pages,resources,images,failures);
    assert(chapter && pages);
    epub_document_clear(&doc);
    free(raster);
}

static void navigation(void)
{
    assert(app_reader_init()==ESP_OK);
    assert(app_reader_open(path,(location_t){0},defaults)==ESP_OK);
    assert(app_reader_item_count()==2);
    char label[128];
    assert(app_reader_item(0,label,sizeof(label)));
    app_reader_render(page,0);
    assert(app_reader_figure(0,other,0) && app_reader_figure(0,other,4));
    assert(!app_reader_item(1,label,sizeof(label)));
    assert(app_reader_stage_link(1)==ESP_OK);
    assert(app_reader_position().chapter==1);
    app_reader_finish_section(false);
    app_reader_render(other,0);
    assert(!memcmp(page,other,sizeof(page)));
    assert(app_reader_stage_link(1)==ESP_OK);
    app_reader_finish_section(true);
    assert(!app_reader_item(0,label,sizeof(label)) && !strcmp(label,"Return from link"));
    assert(app_reader_stage_link(0)==ESP_OK);
    app_reader_finish_section(true);
    assert(!app_reader_position().chapter);
    assert(app_reader_has_page(1));
    app_reader_render(other,1);
    assert(app_reader_turn(1)==ESP_OK);
    app_reader_render(page,0);
    assert(!memcmp(page,other,sizeof(page)));
    location_t pos = app_reader_position();
    assert(pos.offset & 0x80000000u);
    assert(app_reader_open(path,pos,defaults)==ESP_OK);
    app_reader_render(other,0);
    assert(!memcmp(page,other,sizeof(page)));
    assert(epub_read_chapter(path,0,text,sizeof(text))==ESP_OK);
    const char *passage = strstr(text,"legacy passage");
    assert(passage);
    pos.offset = passage-text;
    assert(app_reader_open(path,pos,defaults)==ESP_OK);
    unsigned translated = app_reader_position().offset & 0x7fffffffu;
    rich_document_t doc = {0};
    assert(epub_read_document(path,0,text,sizeof(text),NULL,&doc)==ESP_OK);
    assert(!strncmp(text+translated,"legacy passage",14));
    epub_document_clear(&doc);
    app_reader_close();
    puts("Figure zoom, link rollback, return, prefetch and legacy resume passed");
}

int main(int argc, char **argv)
{
    path = argc > 1 ? argv[1] : "technical.epub";
    walk(argc > 2 ? argv[2] : NULL);
    if (argc == 1) {
        assert(images == 2 && !failures);
        navigation();
    }
}
