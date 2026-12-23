#include "viewport.h"
#include <string.h>

// The top strip is reserved for the shared layout header, never overlaid on text.
enum { HEADER = 52, LEGACY_HEIGHT = 1707 };

unsigned pdf_last_stop(unsigned rows, pdf_view_t v, bool header)
{
    if (v.orientation==PORTRAIT) return 0;
    unsigned visible=540-(header ? HEADER : 0);
    unsigned span=(rows ? rows : LEGACY_HEIGHT)-visible;
    unsigned step=visible-visible*v.overlap/100;
    return (span+step-1)/step;
}

static unsigned pixel(const uint8_t *data, unsigned x, unsigned y)
{
    return (data[y*480+x/2] >> (4*(x&1))) & 15;
}

static void put(uint8_t *dst, unsigned x, unsigned y, unsigned v)
{
    unsigned shift=4*(x&1);
    uint8_t *b=dst+y*480+x/2;
    *b=(*b & ~(15<<shift)) | (v<<shift);
}

void pdf_viewport(uint8_t *dst, const uint8_t *src, unsigned rows, pdf_view_t v, bool header)
{
    unsigned top=header ? HEADER : 0;
    memset(dst,255,540*480);
    if (v.orientation!=PORTRAIT) {
        unsigned visible=540-top;
        unsigned span=(rows ? rows : LEGACY_HEIGHT)-visible;
        unsigned start=v.last ? span*v.stop/v.last : 0;
        if (rows && v.orientation==LANDSCAPE_LEFT) {
            // Rotate during the copy. Reverse the byte order and swap the two pixels in each byte.
            const uint8_t *end=src+(start+visible)*480;
            for (unsigned i=0;i<visible*480;i++) {
                uint8_t pair=*--end;
                dst[i]=(pair>>4)|(pair<<4);
            }
        } else if (rows) memcpy(dst+top*480,src+start*480,visible*480);
        else for (unsigned y=0;y<visible;y++) {
            unsigned sx=959-(y+start)*9/16;
            bool left=v.orientation==LANDSCAPE_LEFT;
            unsigned dy=left ? visible-1-y : y+top;
            for (unsigned x=0;x<960;x++)
                put(dst,left ? 959-x : x,dy,pixel(src,sx,x*9/16));
        }
    } else if (!rows && !header) memcpy(dst,src,540*480);
    else {
        unsigned sw=rows ? 960 : 540, sh=rows ? rows : 960;
        unsigned w=sh*540<=(960-top)*sw ? 540 : (960-top)*sw/sh;
        unsigned h=sh*w/sw;
        for (unsigned x=0;x<w;x++) for (unsigned y=0;y<h;y++) {
            unsigned sx=x*sw/w, sy=y*sh/h;
            put(dst,959-top-(960-top-h)/2-y,(540-w)/2+x,
                rows ? pixel(src,sx,sy) : pixel(src,959-sy,sx));
        }
    }
    if (v.fast) for (unsigned i=0;i<540*480;i++)
        dst[i]=((dst[i]&15)>=9 ? 15 : 0) | (dst[i]>=144 ? 240 : 0);
}
