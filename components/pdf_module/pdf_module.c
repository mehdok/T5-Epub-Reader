#include "pdf_module.h"
#include "book_file.h"
#include "viewport.h"
#include "esp_heap_caps.h"
#include <stdlib.h>
#ifdef ESP_PLATFORM
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/idf_additions.h"
#endif

typedef struct {
    uint8_t *pixels;
    unsigned page, rows;
} page_t;

static book_file_t file;
static pdf_view_t view;
static page_t current, spare;
static bool header;
// Keep the landscape stop while looking at the same page in portrait.
static unsigned landscape_stop;

static bool decode(page_t *slot, unsigned page)
{
    slot->page=0;
    if (!book_file_page(&file,page,slot->pixels,&slot->rows)) return false;
    slot->page=page;
    return true;
}

#ifdef ESP_PLATFORM
// The worker borrows only the spare slot and file cursor. The coordinator
// joins before inspecting that slot, changing pages or releasing storage.
static QueueHandle_t jobs, done;
static bool pending;

static void worker(void *arg)
{
    unsigned page;
    for (;;) {
        if (!xQueueReceive(jobs,&page,portMAX_DELAY)) continue;
        int64_t start=esp_timer_get_time();
        bool ok=decode(&spare,page);
        ESP_LOGI("pdf","prefetch=%u ms=%d ok=%d",page,(int)((esp_timer_get_time()-start)/1000),ok);
        xQueueSend(done,&ok,portMAX_DELAY);
    }
}

static void join(void)
{
    bool ok;
    if (pending && xQueueReceive(done,&ok,portMAX_DELAY)) pending=false;
}

void pdf_prefetch(int direction)
{
    if (!file.file || !spare.pixels || pending) return;
    unsigned page=view.page+(direction<0 ? -1 : 1);
    if (!page || page>view.count || spare.page==page) return;
    if (!jobs) {
        jobs=xQueueCreate(1,sizeof(page));
        done=xQueueCreate(1,sizeof(bool));
        if (!jobs || !done || xTaskCreateWithCaps(worker,"pdf_decode",32768,NULL,1,NULL,
                MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)!=pdPASS) {
            if (jobs) vQueueDelete(jobs);
            if (done) vQueueDelete(done);
            jobs=done=NULL;
            ESP_LOGW("pdf","Prefetch unavailable");
            return;
        }
    }
    pending=xQueueSend(jobs,&page,0)==pdTRUE;
}
#else
static void join(void) {}
void pdf_prefetch(int direction)
{
    unsigned page=view.page+(direction<0 ? -1 : 1);
    if (spare.pixels && page && page<=view.count) decode(&spare,page);
}
#endif

void pdf_close(void)
{
    join();
    book_file_close(&file);
    free(current.pixels);
    free(spare.pixels);
    current=spare=(page_t){0};
    view=(pdf_view_t){0};
}

bool pdf_open(const char *path, location_t saved, bool show_header, reading_orientation_t preferred)
{
    pdf_close();
    if (!book_file_open(&file,path)) return false;
    header=show_header;
    if (preferred==ORIENTATION_COUNT) preferred=file.wide ? LANDSCAPE_RIGHT : PORTRAIT;
    view=(pdf_view_t){.page=1,.count=file.count,.orientation=preferred,.overlap=10};
    if (saved.chapter<file.count && (saved.offset>>16)==0x5044) {
        view.page=saved.chapter+1;
        view.stop=saved.offset&15;
        // Pre-rotation records used bit 4 for the original right-facing layout.
        view.orientation=!(saved.offset & (1u<<4)) ? PORTRAIT :
                         (saved.offset & (1u<<8)) ? LANDSCAPE_LEFT : LANDSCAPE_RIGHT;
        view.fast=(saved.offset>>5)&1;
        view.overlap=((saved.offset>>6)&3)*10;
        if (view.overlap>20) view.overlap=10;
    }
    size_t bytes=file.wide ? BOOK_PAGE_BYTES : PDF_BYTES;
    unsigned caps=MALLOC_CAP_8BIT | MALLOC_CAP_SPIRAM;
    current.pixels=heap_caps_malloc(bytes,caps);
    spare.pixels=heap_caps_malloc(bytes,caps);
    if (!current.pixels || !spare.pixels || !decode(&current,view.page)) {
        pdf_close();
        return false;
    }
    landscape_stop=view.stop;
    view.last=pdf_last_stop(current.rows,view,header);
    if (view.stop>view.last) view.stop=view.last;
    return true;
}

bool pdf_active(void) { return file.file!=NULL; }
pdf_view_t pdf_view(void) { return view; }

location_t pdf_position(void)
{
    unsigned stop=view.orientation==PORTRAIT ? landscape_stop : view.stop;
    return (location_t){view.page-1,0x50440000u | stop |
                       ((view.orientation!=PORTRAIT)<<4) | ((view.orientation==LANDSCAPE_LEFT)<<8) |
                       (view.fast<<5) | ((view.overlap/10)<<6)};
}

bool pdf_navigate(int step, pdf_view_t next)
{
    if (!pdf_active() || (unsigned)next.orientation>=ORIENTATION_COUNT || next.overlap>20 || next.overlap%10) return false;
    if (step) {
        next=view;
        if ((step>0 && next.stop<next.last) || (step<0 && next.stop)) next.stop+=step;
        else {
            next.page+=step;
            next.stop=step<0 ? UINT32_MAX : 0;
        }
    }
    if (!next.page || next.page>view.count) return false;
    if (next.page!=view.page) {
        join();
        if (spare.page!=next.page && !decode(&spare,next.page)) return false;
        page_t old=current;
        current=spare;
        spare=old;
        landscape_stop=0;
    } else if (view.orientation!=PORTRAIT && next.orientation==PORTRAIT) {
        landscape_stop=view.stop;
    } else if (view.orientation==PORTRAIT && next.orientation!=PORTRAIT) {
        next.stop=landscape_stop;
    }
    next.count=file.count;
    next.last=pdf_last_stop(current.rows,next,header);
    if (next.stop>next.last) next.stop=next.last;
    view=next;
    return true;
}

void pdf_render(uint8_t *pixels)
{
    pdf_viewport(pixels,current.pixels,current.rows,view,header);
}

void pdf_set_header(bool enabled)
{
    if (header==enabled) return;
    header=enabled;
    unsigned last=pdf_last_stop(current.rows,view,header);
    if (view.last) view.stop=view.stop*last/view.last;
    view.last=last;
}
