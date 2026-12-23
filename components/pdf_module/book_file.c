#include "book_file.h"
#include "stb_image.h"
#include "esp_heap_caps.h"
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static uint32_t unpack(const uint8_t *p)
{
    return p[0] | (uint32_t)p[1]<<8 | (uint32_t)p[2]<<16 | (uint32_t)p[3]<<24;
}

void book_file_close(book_file_t *book)
{
    if (book->file) fclose(book->file);
    free(book->offset);
    *book = (book_file_t){0};
}

bool book_file_open(book_file_t *book, const char *path)
{
    struct stat st;
    uint8_t h[8];
    *book = (book_file_t){0};
    if (stat(path, &st) || st.st_size < 12 || st.st_size > 128*1024*1024) return false;
    book->file = fopen(path, "rb");
    if (!book->file || fread(h, 1, 8, book->file) != 8) goto fail;
    book->wide = !memcmp(h, "JPG3", 4);
    if (book->wide || !memcmp(h, "JPG2", 4)) book->format = INPUT_JPEG;
    else if (!memcmp(h, "EPD2", 4)) book->format = INPUT_PACKED;
    else goto fail;
    book->count = unpack(h+4);
    if (!book->count || book->count > 8192) goto fail;
    book->offset = calloc(book->count+1, sizeof(uint32_t));
    if (!book->offset) goto fail;
    uint32_t pos = 8+book->count*4;
    if (pos > st.st_size || fread(book->offset, 4, book->count, book->file) != book->count)
        goto fail;
    for (unsigned i = 0; i < book->count; i++) {
        uint32_t len = unpack((const uint8_t *)&book->offset[i]);
        if (len < 4 || len > (book->wide ? 4*1024*1024+20 : 1024*1024) || len > (uint32_t)st.st_size-pos ||
            (book->format == INPUT_PACKED && len != PDF_BYTES)) goto fail;
        book->offset[i] = pos;
        pos += len;
    }
    if (pos != st.st_size) goto fail;
    book->offset[book->count] = pos;
    return true;
fail:
    book_file_close(book);
    return false;
}

static bool pdf_read_frame(FILE *f, input_format_t format, size_t size, uint8_t *out)
{
    if (format == INPUT_PACKED) return size == PDF_BYTES && fread(out,1,size,f) == size;
    if (size < 4 || size > 1024*1024) return false;
    uint8_t *buf = heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!buf) return false;
    int w,h,n;
    bool valid = fread(buf,1,size,f)==size && buf[0]==255 && buf[1]==216 &&
        buf[size-2]==255 && buf[size-1]==217 &&
        stbi_info_from_memory(buf,size,&w,&h,&n) && w==540 && h==960 && (n==1 || n==3);
    uint8_t *gray = valid ? stbi_load_from_memory(buf,size,&w,&h,&n,1) : NULL;
    free(buf);
    if (!gray) return false;
    if (w!=540 || h!=960) { stbi_image_free(gray); return false; }
    for (unsigned x=0;x<540;x++)
        for (unsigned y=0;y<960;y+=2)
            out[x*480+479-y/2]=(gray[y*540+x]&240) | (gray[(y+1)*540+x]>>4);
    stbi_image_free(gray);
    return true;
}

bool book_file_page(book_file_t *book, unsigned number, uint8_t *pixels, unsigned *rows)
{
    if (!number || number > book->count) return false;
    uint32_t pos = book->offset[number-1];
    if (ftell(book->file) != (long)pos && fseek(book->file, pos, SEEK_SET)) return false;
    unsigned left = book->offset[number]-pos;
    *rows = 0; // Original rotated portrait frame.
    if (!book->wide) return pdf_read_frame(book->file, book->format, left, pixels);
    uint8_t bytes[4];
    if (left < 4 || fread(bytes,1,4,book->file)!=4) return false;
    left -= 4;
    unsigned height = unpack(bytes);
    if (height < 540 || height > 2160) return false;
    for (unsigned y=0; y<height; y+=540) {
        if (left < 4 || fread(bytes,1,4,book->file)!=4) return false;
        left -= 4;
        unsigned len = unpack(bytes);
        if (len > left || !pdf_read_frame(book->file, INPUT_JPEG, len, pixels+y*480)) return false;
        left -= len;
    }
    *rows = height;
    return !left;
}

bool pdf_probe(const char *path, bool decode_first, cover_bitmap_t *cover)
{
    book_file_t b;
    if (!book_file_open(&b,path)) return false;
    bool ok=true;
    if (decode_first || cover) {
        uint8_t *data=heap_caps_malloc(b.wide ? BOOK_PAGE_BYTES : PDF_BYTES,
                                       MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        unsigned rows;
        ok=data && book_file_page(&b,1,data,&rows);
        if (ok && cover) {
            unsigned w=rows ? 960 : 540, h=rows ? rows : 960;
            unsigned dw=w*COVER_HEIGHT>h*COVER_WIDTH ? COVER_WIDTH : w*COVER_HEIGHT/h;
            unsigned dh=h*dw/w;
            memset(cover,255,sizeof(*cover));
            for (unsigned y=0;y<dh;y++) for (unsigned x=0;x<dw;x++) {
                unsigned sx=x*w/dw, sy=y*h/dh;
                unsigned src=rows ? sy*960+sx : sx*960+959-sy;
                unsigned dst=(y+(COVER_HEIGHT-dh)/2)*COVER_WIDTH+x+(COVER_WIDTH-dw)/2;
                unsigned shift=4*(1-(dst&1));
                unsigned gray=(data[src/2]>>(4*(src&1)))&15;
                cover->pixels[dst/2]=(cover->pixels[dst/2]&~(15<<shift))|(gray<<shift);
            }
        }
        free(data);
    }
    book_file_close(&b);
    return ok;
}
