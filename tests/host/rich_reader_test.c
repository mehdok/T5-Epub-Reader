#include "app_reader.h"
#include "epub_rich.h"
#include "library_manager.h"
#include "layout_module.h"
#include "rich_layout.h"
#include <assert.h>
#include "cache.h"
#include <fcntl.h>
#include <glob.h>
#include <sys/stat.h>
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *path;
static reading_orientation_t orientation;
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
            unsigned next = layout_document_page(NULL,text,pos,NULL,defaults,&doc,image,orientation);
            assert(next > pos && next <= doc.length && n < 8192);
            char header[48];
            snprintf(header,sizeof(header),"Chapter %u    Page %u",chapter+1,n+1);
            assert(layout_document_page(page,text,pos,&(book_header_t){.progress=header},defaults,&doc,image,orientation) == next);
            if (dir && chapter<12 && n<32) export_page(dir,chapter,n);
            if (!n || !dir) {
                reading_style_t binary = READING_DEFAULTS;
                binary[TYPE_INK] = 2;
                assert(layout_document_page(other,text,pos,&(book_header_t){.progress=header},binary,&doc,image,orientation)==next);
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
    raster = NULL;
}

static void check_rotation(void)
{
    layout_book_battery(page, 3900, LANDSCAPE_LEFT);
    layout_book_battery(other, 3900, LANDSCAPE_RIGHT);
    for (size_t i = 0; i < sizeof(page); ++i) {
        uint8_t b = other[sizeof(page)-1-i];
        assert(page[i] == (uint8_t)((b >> 4) | (b << 4)));
    }
    layout_book_battery(page, 0, LANDSCAPE_LEFT);
    layout_book_battery(other, 0, LANDSCAPE_RIGHT);
}

// Only called on our generated fixture inside the temporary test directory.
static void verify_chapter_cache(void)
{
    rich_document_t doc = {0};
    assert(app_reader_open(path,(location_t){0},defaults,PORTRAIT)==ESP_OK);
    assert(app_reader_render(page,0));
    const epub_contents_t *toc = app_reader_contents();
    assert(toc && toc->count == 2);
    unsigned offset = toc->entries[0].offset;
    assert(offset && offset < strlen(app_reader_sample()));
    assert(!strncmp(app_reader_sample()+offset,"Test heading",12));
    app_reader_close();

    // Preserve the book identity but make EPUB extraction impossible.
    struct stat saved;
    assert(!stat(path,&saved) && !rename(path,"fixture-original"));
    FILE *f = fopen(path,"wb");
    assert(f && !fseek(f,saved.st_size-1,SEEK_SET) && fputc(0,f)==0 && !fclose(f));
    struct timespec times[2]={{saved.st_mtime,0},{saved.st_mtime,0}};
    assert(!utimensat(AT_FDCWD,path,times,0));
    assert(!library_chapter_load(path,0,text,2,&doc));
    assert(library_chapter_load(path,0,text,sizeof(text),&doc));
    assert(doc.anchors_complete && doc.anchor_count && doc.resource_count >= 2);
    assert(!strcmp(doc.resources[1].fragment,"go"));
    epub_document_clear(&doc);
    assert(app_reader_open(path,(location_t){0},defaults,PORTRAIT)==ESP_OK);
    assert(app_reader_render(other,0) && !memcmp(page,other,sizeof(page)));
    toc = app_reader_contents();
    assert(toc && toc->entries[0].offset == offset);
    assert(app_reader_stage_section(0)==ESP_OK);
    app_reader_finish_section(true);
    assert(app_reader_section()==0);
    app_reader_close();
    times[1].tv_sec += 10;
    assert(!utimensat(AT_FDCWD,path,times,0));
    assert(!library_chapter_load(path,0,text,sizeof(text),&doc));
    assert(!rename("fixture-original",path));

    // Damage the metadata CRC, then confirm normal open repairs the entry.
    glob_t files = {0};
    assert(!glob(CACHE_DIR "/chapters/*/00000000.bin",0,NULL,&files) && files.gl_pathc == 1);
    f = fopen(files.gl_pathv[0],"r+b");
    assert(f && !fseek(f,-1,SEEK_END));
    int byte = fgetc(f);
    assert(byte >= 0 && !fseek(f,-1,SEEK_END) && fputc(byte^1,f) >= 0 && !fclose(f));
    globfree(&files);
    assert(!library_chapter_load(path,0,text,sizeof(text),&doc));
    assert(app_reader_open(path,(location_t){0},defaults,PORTRAIT)==ESP_OK);
    app_reader_close();
    assert(library_chapter_load(path,0,text,sizeof(text),&doc));
    epub_document_clear(&doc);
    library_invalidate(path);
    assert(!library_chapter_load(path,0,text,sizeof(text),&doc));
    puts("Warm chapter pixels, anchors, identity, corruption recovery and invalidation passed");
}

static void verify_image_turns(void)
{
    reading_style_t mono = READING_DEFAULTS;
    mono[TYPE_INK] = 2;
    for (unsigned dir = PORTRAIT; dir < ORIENTATION_COUNT; ++dir) {
        assert(app_reader_open(path,(location_t){0},mono,dir)==ESP_OK);
        assert(app_reader_render(page,0));
        assert(app_reader_has_page(1) && app_reader_turn(1)==ESP_OK);
        assert(!app_reader_render(other,0));
        assert(app_reader_render(other,-1));
        assert(!memcmp(page,other,sizeof(page)));
        assert(app_reader_turn(-1)==ESP_OK);
        assert(app_reader_render(page,0) && !memcmp(page,other,sizeof(page)));
        app_reader_close();
    }
    puts("Prefetched and freshly rendered monochrome image pages match in all orientations");
}

static void navigation(void)
{
    assert(app_reader_open(path,(location_t){0},defaults, PORTRAIT)==ESP_OK);
    for (unsigned zoom = 0; zoom <= 4; ++zoom) {
        app_reader_reflow(defaults, LANDSCAPE_LEFT);
        assert(app_reader_figure(0,page,zoom));
        app_reader_reflow(defaults, LANDSCAPE_RIGHT);
        assert(app_reader_figure(0,other,zoom));
        check_rotation();
    }
    app_reader_reflow(defaults, PORTRAIT);
    assert(app_reader_item_count()==2);
    char label[128];
    assert(app_reader_item(0,label,sizeof(label)));
    assert(app_reader_render(page,0));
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
    app_reader_reflow(defaults, LANDSCAPE_LEFT);
    assert(app_reader_position().offset == pos.offset);
    app_reader_render(page,0);
    app_reader_reflow(defaults, LANDSCAPE_RIGHT);
    assert(app_reader_position().offset == pos.offset);
    app_reader_render(other,0);
    check_rotation();
    assert(app_reader_open(path,pos,defaults,LANDSCAPE_RIGHT)==ESP_OK);
    app_reader_render(page,0);
    assert(!memcmp(page,other,sizeof(page)));
    app_reader_reflow(defaults, PORTRAIT);
    app_reader_render(page,0);
    assert(app_reader_open(path,pos,defaults, PORTRAIT)==ESP_OK);
    app_reader_render(other,0);
    assert(!memcmp(page,other,sizeof(page)));
    assert(epub_read_chapter(path,0,text,sizeof(text))==ESP_OK);
    const char *passage = strstr(text,"legacy passage");
    assert(passage);
    pos.offset = passage-text;
    assert(app_reader_open(path,pos,defaults, PORTRAIT)==ESP_OK);
    unsigned translated = app_reader_position().offset & 0x7fffffffu;
    rich_document_t doc = {0};
    assert(epub_read_document(path,0,text,sizeof(text),NULL,&doc)==ESP_OK);
    assert(!strncmp(text+translated,"legacy passage",14));
    epub_document_clear(&doc);
    app_reader_close();
    puts("Figure zoom, link rollback, return, prefetch and legacy resume passed");
}

static void verify_header(reading_orientation_t direction, unsigned expected)
{
    assert(app_reader_open(path,(location_t){0},defaults,direction)==ESP_OK);
    app_reader_set_header(true);
    app_reader_render(page,0);
    app_reader_set_header(false);
    app_reader_render(other,0);
    assert(memcmp(page,other,sizeof(page)));
    app_reader_set_header(true);
    app_reader_render(other,0);
    assert(!memcmp(page,other,sizeof(page)));
    if (expected <= 10) {
        app_reader_set_header(false);
        for (unsigned n = 2; n <= expected; ++n)
            assert(app_reader_turn(1) == ESP_OK);
        assert(app_reader_turn(1) == ESP_ERR_NOT_FOUND);
    }
    app_reader_close();
}

int main(int argc, char **argv)
{
    orientation = argc > 3 ? atoi(argv[3]) : PORTRAIT;
    assert((unsigned)orientation < ORIENTATION_COUNT);
    path = argc > 1 ? argv[1] : "technical.epub";
    assert(app_reader_init()==ESP_OK);
    walk(argc > 2 ? argv[2] : NULL);
    verify_header(orientation,pages);
    if (argc == 1) {
        assert(images == 2 && !failures);
        for (orientation = LANDSCAPE_LEFT; orientation < ORIENTATION_COUNT; ++orientation) {
            pages = images = failures = 0;
            walk(NULL);
            verify_header(orientation,pages);
            assert(images && !failures);
        }
        verify_chapter_cache();
        verify_image_turns();
        navigation();
    }
}
