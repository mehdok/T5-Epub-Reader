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
    assert(pdf_open(path,(location_t){0},true,ORIENTATION_COUNT));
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
    assert(pdf_open(path,end,true,LANDSCAPE_LEFT));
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
    v.orientation=v.orientation==PORTRAIT ? LANDSCAPE_RIGHT : PORTRAIT;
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

static void rotation(void)
{
    static uint8_t src[2160*480];
    for (unsigned i=0;i<sizeof(src);i++) src[i]=(uint8_t)(i*13+i/480);
    const unsigned heights[]={0,540,1358,2160};
    for (unsigned j=0;j<4;j++) for (int header=0;header<=1;header++) {
        unsigned rows=heights[j];
        pdf_view_t v={.orientation=LANDSCAPE_RIGHT,.overlap=10};
        v.last=pdf_last_stop(rows,v,header);
        for (v.stop=0;v.stop<=v.last;v.stop++) {
            v.orientation=LANDSCAPE_RIGHT;
            pdf_viewport(first,src,rows,v,header);
            v.orientation=LANDSCAPE_LEFT;
            assert(v.last==pdf_last_stop(rows,v,header));
            pdf_viewport(frame,src,rows,v,header);
            for (size_t i=0;i<sizeof(frame);i++) {
                uint8_t pair=first[sizeof(frame)-1-i];
                assert(frame[i]==(uint8_t)((pair<<4)|(pair>>4)));
            }
        }
    }
}

static void resume_rotation(const char *path)
{
    assert(pdf_open(path,(location_t){0},true,LANDSCAPE_LEFT));
    assert(pdf_view().orientation==LANDSCAPE_LEFT);
    pdf_close();
    location_t old={1,0x50440000u | (1u<<4) | (1u<<6) | 2};
    assert(pdf_open(path,old,true,LANDSCAPE_LEFT));
    pdf_view_t v=pdf_view();
    assert(v.orientation==LANDSCAPE_RIGHT && v.stop==2);
    v.orientation=PORTRAIT;
    assert(pdf_navigate(0,v) && pdf_view().stop==0);
    location_t saved=pdf_position();
    pdf_close();
    assert(pdf_open(path,saved,true,LANDSCAPE_RIGHT));
    v=pdf_view();
    assert(v.orientation==PORTRAIT);
    v.orientation=LANDSCAPE_LEFT;
    assert(pdf_navigate(0,v) && pdf_view().stop==2);
    saved=pdf_position();
    pdf_close();
    assert(pdf_open(path,saved,true,PORTRAIT));
    v=pdf_view();
    assert(v.page==2 && v.orientation==LANDSCAPE_LEFT && v.stop==2);
    v.orientation=LANDSCAPE_RIGHT;
    assert(pdf_navigate(0,v) && pdf_view().stop==2);
    assert(pdf_position().offset==old.offset);
    pdf_close();
    puts("PDF landscape rotation, legacy positions and preferred direction passed");
}

int main(int argc, char **argv)
{
    if (argc>1) { check(argv[1]); return 0; }
    for (unsigned h=540;h<=2160;h++) for (unsigned o=0;o<=20;o+=10) {
        pdf_view_t v={.orientation=LANDSCAPE_RIGHT,.overlap=o};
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
    rotation();
    resume_rotation("example.epb");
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
