#include "pdf_module.h"
#include "viewport.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t frame[540*480], first[540*480];
static cover_bitmap_t cover;

static void check(const char *path)
{
    assert(pdf_probe(path,true,&cover));
    assert(pdf_open(path,(location_t){0},true));
    pdf_view_t v=pdf_view();
    pdf_render(first);
    unsigned count=v.count;
    assert(count && v.page==1 && !v.stop);
    for (unsigned page=1; page<=count; page++) {
        assert(pdf_view().page==page && !pdf_view().stop);
        pdf_prefetch(1);
        unsigned stops=pdf_view().last;
        for (unsigned i=0;i<stops;i++) {
            assert(pdf_navigate(1,v));
            assert(pdf_view().stop==i+1);
        }
        pdf_render(frame);
        assert(pdf_navigate(1,v)==(page<count));
    }
    location_t end=pdf_position();
    pdf_close();
    assert(pdf_open(path,end,true));
    pdf_render(first);
    assert(!memcmp(first,frame,sizeof(frame)));
    if (count>1) {
        v=pdf_view();
        v.page=2;
        v.stop=0;
        assert(pdf_navigate(0,v));
        assert(pdf_navigate(-1,v));
        assert(pdf_view().page==1 && pdf_view().stop==pdf_view().last);
    }
    v=pdf_view();
    v.landscape=!v.landscape;
    v.fast=true;
    v.overlap=20;
    assert(pdf_navigate(0,v));
    pdf_set_header(false);
    pdf_render(frame);
    for (size_t i=0;i<sizeof(frame);i++)
        assert(frame[i]==0 || frame[i]==15 || frame[i]==240 || frame[i]==255);
    pdf_close();
    printf("PDF navigation passed for %u pages\n",count);
}

int main(int argc, char **argv)
{
    if (argc>1) { check(argv[1]); return 0; }
    for (unsigned h=540;h<=2160;h++) for (unsigned o=0;o<=20;o+=10) {
        pdf_view_t v={.landscape=true,.overlap=o};
        unsigned n=pdf_last_stop(h,v,true);
        assert(n && n<=5 && (h-488+n-1)/n<=488-488*o/100);
    }
    const unsigned char header[]={'E','P','D','2',2,0,0,0,128,244,3,0,128,244,3,0};
    FILE *f=fopen("example.epb","wb");
    assert(f && fwrite(header,1,sizeof(header),f)==sizeof(header));
    for (int i=0;i<2;i++) {
        memset(frame,i?255:0,sizeof(frame));
        assert(fwrite(frame,1,sizeof(frame),f)==sizeof(frame));
    }
    fclose(f);
    check("example.epb");
    f=fopen("example.epb","ab");
    assert(f && fputc(1,f)==1);
    fclose(f);
    assert(!pdf_probe("example.epb",true,NULL));
    f=fopen("example.epb","wb");
    const unsigned char bad[]={'J','P','G','3',1,0,0,0,8,0,0,0,28,2,0,0,255,255,255,255};
    assert(f && fwrite(bad,1,sizeof(bad),f)==sizeof(bad));
    fclose(f);
    assert(!pdf_probe("example.epb",true,NULL));
    remove("example.epb");
}
