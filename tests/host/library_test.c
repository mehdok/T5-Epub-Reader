#include <fcntl.h>
#include "library_manager.h"
#include "cache.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <dirent.h>
#include <unistd.h>
#include <sys/stat.h>

static unsigned lookups;
unsigned settings_saved_chapter(const char *path)
{
    assert(path && *path);
    ++lookups;
    return 17;
}

static void damage(const char *folder)
{
    DIR *dir = opendir(folder);
    assert(dir);
    struct dirent *entry;
    unsigned damaged = 0;
    while ((entry = readdir(dir))) {
        if (!strstr(entry->d_name, ".bin")) continue;
        char path[512];
        snprintf(path, sizeof(path), "%s/%s", folder, entry->d_name);
        FILE *file = fopen(path, "wb");
        assert(file && fwrite("bad", 1, 3, file) == 3 && !fclose(file));
        ++damaged;
    }
    closedir(dir);
    assert(damaged);
}

static double ms(void)
{
    struct timespec t;
    timespec_get(&t, TIME_UTC);
    return 1000.0*t.tv_sec + t.tv_nsec/1000000.0;
}

static void scale(unsigned limit)
{
    unsigned n = 0;
    const unsigned sizes[] = {64,65,100,500,1000,5000};
    for (unsigned k = 0; k < sizeof(sizes)/sizeof(*sizes) && sizes[k] <= limit; ++k) {
        char path[128];
        while (n < sizes[k]) {
            snprintf(path, sizeof(path), BOOK_DIR "book%04u.epub", ++n);
            assert(!link("one.epub", path));
        }
        unlink(CACHE_DIR "/library.idx");
        double t = ms();
        assert(library_rescan() == ESP_OK && library_count() == n && !library_partial());
        assert(library_find(path) == (int)n-1);
        assert(!strcmp(library_path(n-1), path));
        assert(!library_path(n));
        library_sort(LIBRARY_TITLE);
        assert(library_flush() == ESP_OK);
        double cold = ms();
        assert(library_rescan() == ESP_OK && library_count() == n);
        double warm = ms();
        library_sort(LIBRARY_AUTHOR);
        double sorted = ms();
        assert(library_search("missing", 0) == -1);
        printf("%u books: index %.1f ms, warm scan %.1f ms, validate/sort %.1f ms, search %.1f ms\n",
               n, cold-t, warm-cold, sorted-warm, ms()-sorted);
    }
}

static void check_png(const char *name, uint8_t expected)
{
    FILE *file = fopen(name, "rb");
    assert(file && !fseek(file, 0, SEEK_END));
    long length = ftell(file);
    assert(length > 0);
    char *data = malloc(length);
    cover_bitmap_t art;
    rewind(file);
    assert(data && fread(data, length, 1, file) == 1);
    assert(cover_render(data, length, &art));
    for (unsigned i = 0; i < COVER_BYTES; ++i) assert(art.pixels[i] == expected);
    rewind(file);
    assert(fread(data, length, 1, file) == 1);
    assert(!cover_render(data, length-1, &art));
    fclose(file);
    free(data);
}

int main(int argc, char **argv)
{
    check_png("large.png", 0x33);
    check_png("alpha.png", 0x99);
    assert(mkdir("books",0755)==0);
    assert(library_rescan() == ESP_OK && !library_count());
    assert(!link("one.epub", BOOK_DIR ".ignored.epub"));
    assert(!link("one.epub", BOOK_DIR "text.txt"));
    assert(!mkdir(BOOK_DIR "folder.epub",0755));
    const char *path = BOOK_DIR "a.EPUB";
    assert(!link("one.epub",path) && !link("two.epub",BOOK_DIR "b.epub"));
    const char *pdf=BOOK_DIR "manual.EPB";
    FILE *doc=fopen(pdf,"wb");
    const unsigned char header[]={'E','P','D','2',1,0,0,0,128,244,3,0};
    assert(doc && fwrite(header,1,sizeof(header),doc)==sizeof(header));
    assert(!fseek(doc,259199,SEEK_CUR) && fputc(255,doc)==255 && !fclose(doc));
    assert(library_rescan()==ESP_OK && library_count()==3);
    int pi=library_find(pdf);
    library_book_t entry;
    cover_bitmap_t front;
    assert(pi>=0 && library_get_book(pi,&entry) && !strcmp(entry.author,"PDF"));
    assert(library_get_cover(pi,&front) && front.pixels[COVER_BYTES/2+45]==0);
    library_close();
    assert(library_resume(pdf));
    library_invalidate(pdf);
    library_close();
    assert(!unlink(pdf));
    lookups=0;
    assert(!library_resume(BOOK_DIR "../one.epub") && !library_resume(BOOK_DIR ".ignored.epub"));
    assert(!library_resume(BOOK_DIR "folder.epub") && !library_resume(BOOK_DIR "missing.epub"));
    assert(library_resume(path) && library_count()==1 && library_partial());
    assert(!strcmp(library_path(0),path));
    assert(!library_cached_title(0) && !library_cached_title(1));
    assert(library_flush()==ESP_OK && access(CACHE_DIR "/library.idx",F_OK)!=0);
    assert(library_rescan() == ESP_OK && library_count()==2);
    library_book_t book;
    assert(library_get_book(0,&book) && !strcmp(book.title,"Wind & Sea"));
    assert(!strcmp(library_cached_title(0),"Wind & Sea"));
    assert(!strcmp(book.author,"Ann Walker") && book.chapter==17 && lookups==1);
    assert(library_get_book(0,&book) && lookups==1);
    library_progress_changed(0);
    assert(library_get_book(0,&book) && lookups==2);
    assert(library_search("walker",0)==0 && library_search("APPLE",0)==1);
    library_sort(LIBRARY_TITLE);
    assert(library_find(path)==1);
    library_sort(LIBRARY_FILENAME);
    cover_bitmap_t cover, second;
    assert(library_get_cover(0,&cover));
    assert(cover.pixels[0]==0 && cover.pixels[COVER_BYTES-1]==255);
    assert(!library_get_cover(1,&second));
    static epub_contents_t toc;
    assert(library_contents_load(path,&toc)==ESP_OK && toc.count==1 && toc.entries[0].nested==false);
    assert(!strcmp(toc.entries[0].fragment,"start"));
    assert(library_flush()==ESP_OK);
    rich_resource_t diagram = {.path="cover.png", .image=true};
    assert(!library_figure(path,&diagram,false) && diagram.width == 2 && diagram.height == 3);
    uint8_t *raster = library_figure(path,&diagram,true);
    assert(raster && raster[0] == 0 && raster[2] == 128 && raster[5] == 255);
    free(raster);
    // Preserve identity but hide the source bytes. A successful lookup proves a cache hit.
    struct stat saved;
    assert(!stat(path,&saved));
    assert(!unlink(path));
    FILE *f=fopen(path,"wb");
    assert(f && !fseek(f,saved.st_size-1,SEEK_SET) && fputc(0,f)==0 && !fclose(f));
    struct timespec times[2]={{saved.st_mtime,0},{saved.st_mtime,0}};
    assert(!utimensat(AT_FDCWD,path,times,0));
    assert(library_rescan()==ESP_OK);
    assert(library_get_book(0,&book) && !strcmp(book.title,"Wind & Sea"));
    assert(library_get_cover(0,&second) && !memcmp(&cover,&second,sizeof(cover)));
    raster = library_figure(path,&diagram,true);
    assert(raster && raster[2] == 128);
    free(raster);
    memset(&toc,0,sizeof(toc));
    assert(library_contents_load(path,&toc)==ESP_OK && toc.count==1 && toc.entries[0].offset==UINT32_MAX);
    assert(!unlink(path) && !link("one.epub",path));
    damage(CACHE_DIR "/figures");
    raster = library_figure(path,&diagram,true);
    assert(raster && raster[2] == 128);
    free(raster);
    damage(CACHE_DIR "/covers");
    damage(CACHE_DIR "/toc");
    f=fopen(CACHE_DIR "/library.idx","wb");
    assert(f && !fclose(f));
    assert(library_rescan()==ESP_OK);
    assert(library_get_book(0,&book) && !strcmp(book.author,"Ann Walker"));
    assert(library_get_cover(0,&second) && !memcmp(&cover,&second,sizeof(cover)));
    assert(library_contents_load(path,&toc)==ESP_OK && toc.count==1);
    assert(library_flush()==ESP_OK);
    library_invalidate(path);
    assert(library_flush()==ESP_OK);
    struct stat index;
    assert(!stat(CACHE_DIR "/library.idx",&index) && index.st_size==12);
    assert(!unlink(path) && !rename(BOOK_DIR "b.epub",path));
    assert(library_rescan()==ESP_OK && library_count()==1);
    assert(library_get_book(0,&book) && !strcmp(book.title,"Apple") && !library_get_cover(0,&second));
    assert(!unlink(path));
    assert(!rename(CACHE_DIR, "archive"));
    f=fopen(CACHE_DIR,"wb");
    assert(f && !fclose(f));
    assert(!link("one.epub",path));
    assert(library_rescan()==ESP_OK && library_get_book(0,&book) && !strcmp(book.title,"Wind & Sea"));
    assert(library_get_cover(0,&cover) && library_flush()==ESP_FAIL);
    assert(!unlink(CACHE_DIR) && !unlink(path));
    scale(argc>1 ? (unsigned)atoi(argv[1]) : 100);
    library_close();
    puts("Dynamic library, thumbnails, contents, cache recovery and fallback passed");
}
