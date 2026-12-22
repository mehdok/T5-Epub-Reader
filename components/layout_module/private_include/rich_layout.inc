// Included by layout_module.c to share its packed pixel, glyph and header primitives.
static unsigned run_at(const rich_document_t *doc, unsigned offset)
{
    unsigned lo = 0, hi = doc->count;
    while (lo+1 < hi) {
        unsigned mid = lo + (hi-lo)/2;
        if (doc->runs[mid].start <= offset) lo = mid;
        else hi = mid;
    }
    return lo;
}

static const font_t *run_face(rich_style_t s, const reading_style_t choice)
{
    static const font_t mono = FACE(6,20);
    if (s.flags & RT_CODE) return &mono;
    unsigned size = choice[TYPE_SIZE];
    if (s.heading && s.heading <= 2) size = 2;
    else if (s.heading && size < 2) ++size;
    else if ((s.flags & RT_CAPTION) && size) --size;
    return &faces[choice[TYPE_FACE]][size];
}

// Slant the existing glyphs for emphasis without changing their advance.
static void rich_glyph(canvas_t p, const glyph_t *g, const font_t *face, int x, int baseline,
                       rich_style_t s, bool heavy)
{
    const uint8_t *bitmap = face->bitmap + g->bitmap_offset;
    for (int j = 0; j < g->height; ++j) {
        int y = g->top+j;
        int skew = (s.flags & RT_ITALIC) ? -y/5 : 0;
        for (int i = 0; i < g->width; ++i) {
            unsigned k = j*g->width+i;
            int shade = 15-((bitmap[k/2] >> (k%2 ? 0 : 4)) & 15);
            if (shade == 15) continue;
            int dx = x+g->left+skew+i;
            canvas_gray(p,dx,baseline+y,shade);
            if (heavy) canvas_gray(p,dx+1,baseline+y,shade);
        }
    }
}

// One glyph walk measures the line, then a second walk paints just the
// accepted range. Fixed-width code preserves spaces even at a soft wrap.
static unsigned rich_line(canvas_t p, const rich_document_t *doc, const char *text,
                          unsigned start, unsigned stop, int x, int baseline, int width,
                          const reading_style_t choice)
{
    unsigned run = run_at(doc,start), pos = start, wrap = start;
    int used = 0;
    bool pre = doc->runs[run].style.flags & RT_PRE;
    if (pre) {
        // Keep relative nesting on a narrow panel. Consume the full original
        // whitespace range even when a publisher uses very deep alignment.
        int columns = 0;
        while (pos < stop && (text[pos] == ' ' || text[pos] == '\t')) {
            columns += text[pos] == ' ' ? 1 : 4-columns%4;
            ++pos;
        }
        if (columns > 4) columns = 4+(columns-1)/4;
        if (columns > 10) columns = 10;
        used = columns*12;
        if (used > width/3) used = width/3;
    }
    while (pos < stop && text[pos] != '\n') {
        while (run+1 < doc->count && doc->runs[run+1].start <= pos) ++run;
        rich_style_t s = doc->runs[run].style;
        const font_t *face = run_face(s,choice);
        const char *next = text+pos;
        const glyph_t *g = next_glyph(&next,face);
        bool space = text[pos] == ' ' || text[pos] == '\t';
        int advance = g ? g->advance : 0;
        if (text[pos] == '\t') advance = 48-used%48;
        if (!pre && space) wrap = pos;
        if (pre && used >= width/3 && pos > start && strchr(" ,;([=/",text[pos-1]))
            wrap = pos;
        if (!p.pixels && used+advance > width && pos > start)
            return wrap > start ? wrap : pos;
        if (p.pixels && g && !space && text[pos] != '\x1c' && text[pos] != '\x1e') {
            rich_glyph(p,g,face,x+used,baseline,s,choice[TYPE_WEIGHT] || s.heading || (s.flags & RT_BOLD));
        }
        if (p.pixels && (s.flags & (RT_LINK|RT_UNDERLINE))) canvas_ink(p,x+used,baseline+4,advance,1);
        used += advance;
        pos = next-text;
    }
    return pos;
}

static void paint_bitmap(canvas_t p, rich_bitmap_t image, int left, int top,
                         unsigned width, unsigned height, bool mono)
{
    // Area averaging keeps thin schematic lines visible when scaling down.
    int16_t errors[2][LAYOUT_NATIVE_WIDTH+2] = {0};
    for (unsigned y = 0; y < height; ++y) {
        int16_t *row = errors[y%2]+1, *next = errors[1-y%2]+1;
        if (mono) memset(next,0,width*sizeof(*next));
        for (unsigned x = 0; x < width; ++x) {
            unsigned sum = 0, samples = 0;
            unsigned bottom = ((y+1)*image.height+height-1)/height;
            unsigned right = ((x+1)*image.width+width-1)/width;
            for (unsigned j = y*image.height/height; j < bottom; ++j)
                for (unsigned i = x*image.width/width; i < right; ++i) {
                    sum += image.pixels[j*image.width+i];
                    ++samples;
                }
            int value = sum/samples;
            int gray = (value+8)/17;
            if (mono) {
                value += row[x]/16;
                gray = value >= 128 ? 15 : 0;
                int error = value-gray*17;
                row[x+1] += 7*error;
                if (x) next[x-1] += 3*error;
                next[x] += 5*error;
                next[x+1] += error;
            }
            canvas_gray(p,left+x,top+y,gray);
        }
    }
}

static void fit_figure(unsigned w, unsigned h, unsigned max_w, unsigned max_h,
                       unsigned *width, unsigned *height)
{
    *width = max_w;
    *height = (h*max_w+w-1)/w;
    if (*height > max_h) {
        *height = max_h;
        *width = (w*max_h+h-1)/h;
    }
}

static void rich_marker(canvas_t p, rich_style_t s, int x, int baseline)
{
    if (s.marker < 0) {
        canvas_ink(p,x-19,baseline-12,9,7);
        canvas_ink(p,x-18,baseline-13,7,9);
    } else if (s.marker) {
        char label[16];
        snprintf(label,sizeof(label),"%d.",s.marker);
        line_t line = measure_font(label,96,small);
        canvas_draw_font(p,line,x-line.width-8,baseline,small,false);
    }
}

// Lay out short, single-paragraph cells together. Tall or complex rows fall
// back to sequential cells, so an individual cell may still span pages.
static unsigned table_row(canvas_t p, const rich_document_t *doc, const char *text, unsigned pos,
                          const reading_style_t choice, body_t body, int *top)
{
    enum { COLUMNS = 4, LINES = 8 };
    unsigned start[COLUMNS][LINES], stop[COLUMNS][LINES], end[COLUMNS], lines[COLUMNS] = {0};
    unsigned after = pos, columns = 0, tallest = 1;
    do {
        if (columns == COLUMNS) return pos;
        unsigned begin = ++after;
        while (after < doc->length && text[after] != '\n') ++after;
        if (after == begin) return pos;
        start[columns][0] = begin;
        end[columns++] = after;
        if (after < doc->length) ++after;
    } while (after < doc->length && text[after] == '\x1c');
    if (columns < 2) return pos;
    int total = p.width-2*body.margin;
    int w = total/(int)columns;
    for (unsigned c = 0; c < columns; ++c) {
        unsigned cursor = start[c][0];
        while (cursor < end[c]) {
            if (lines[c] == LINES) return pos;
            unsigned n = lines[c]++;
            start[c][n] = cursor;
            cursor = rich_line((canvas_t){0},doc,text,cursor,end[c],0,0,w-16,choice);
            stop[c][n] = cursor;
            while (cursor < end[c] && text[cursor] == ' ') ++cursor;
        }
        if (lines[c] > tallest) tallest = lines[c];
    }
    int height = tallest*body.step+10;
    if (*top+height > p.height-BODY_BOTTOM_MARGIN) return 0;
    if (p.pixels) {
        for (unsigned c = 0; c < columns; ++c) {
            int x = body.margin+w*c;
            canvas_frame(p,x,*top,w+1,height,1);
            for (unsigned n = 0; n < lines[c]; ++n)
                rich_line(p,doc,text,start[c][n],stop[c][n],x+7,*top+5+body.size+n*body.step,w-16,choice);
        }
    }
    *top += height;
    return after;
}

size_t layout_document_page(uint8_t *pixels, const char *text, size_t offset, const book_header_t *header,
                            const reading_style_t choice, const rich_document_t *doc, rich_image_fn image,
                            reading_orientation_t orientation)
{
    canvas_t p = canvas(pixels, orientation);
    if (!doc || !doc->count) return plain_page(p,text,offset,header,choice);
    if (p.pixels) memset(p.pixels,255,LAYOUT_PAGE_BYTES);
    body_t body = body_style(choice);
    int top = BODY_TOP;
    unsigned pos = offset;
    while (pos < doc->length) {
        unsigned r = run_at(doc,pos);
        rich_style_t s = doc->runs[r].style;
        bool first = !pos || text[pos-1] == '\n';
        int inset = (s.indent > 4 ? 4 : s.indent)*30 + ((s.flags & RT_QUOTE) ? 22 : 0);
        if (s.flags & (RT_PRE|RT_CELL)) inset += 14;
        int left = body.margin+inset;
        if (s.marker && left < 40) left = 40;
        if (s.marker >= 10 && left < 86) left = 86;
        int width = p.width-body.margin-left-5;
        if (text[pos] == '\x1e' && (s.flags & (RT_IMAGE|RT_RULE))) {
            rich_resource_t *item = s.resource ? &doc->resources[s.resource-1] : NULL;
            unsigned end = pos+1;
            while (end < doc->length && text[end] != '\n') ++end;
            unsigned w = 0, h = 0;
            if (item && image && item->image) {
                image(item,false);
                if (item->width && item->height) {
                    unsigned available = p.width-2*body.margin;
                    if (item->width < available) available = item->width;
                    fit_figure(item->width,item->height,available,orientation == PORTRAIT ? 760 : 400,&w,&h);
                }
            }
            if (!h && !(s.flags & RT_RULE) && end > pos+1) {
                // Let a missing or unsupported image's description wrap as prose.
                ++pos;
                continue;
            }
            int block = (s.flags & RT_RULE) ? 24 : h ? (int)h+14 : 48;
            if (top+block > p.height-BODY_BOTTOM_MARGIN-2 && pos > offset) break;
            if (p.pixels) {
                if (s.flags & RT_RULE) canvas_ink(p,left,top+10,width,2);
                else {
                    rich_bitmap_t bitmap = h ? image(item,true) : (rich_bitmap_t){0};
                    if (bitmap.pixels)
                        paint_bitmap(p,bitmap,(p.width-w)/2,top+5,w,h,choice[TYPE_INK]!=0);
                    else canvas_clipped(p,end > pos+1 ? text+pos+1 : "[Image unavailable]",left,top+31,width);
                }
            }
            top += block;
            pos = end + (end < doc->length);
            continue;
        }
        if (text[pos] == '\x1e') { ++pos; continue; }
        if (text[pos] == '\x1b') {
            unsigned next = table_row(p,doc,text,pos,choice,body,&top);
            if (!next && pos > offset) break;
            if (next > pos) { pos = next; continue; }
        }
        bool cell = text[pos] == '\x1b' || text[pos] == '\x1c';
        unsigned start = pos+cell;
        if (first && s.heading && pos != offset) top += 12;
        if (first && pos && (doc->runs[run_at(doc,pos-1)].style.flags & RT_PRE) &&
            !(s.flags & RT_PRE)) top += 10;
        int step = (s.flags & RT_PRE) ? 30 : s.heading ? 44 : body.step;
        if (top+step > p.height-BODY_BOTTOM_MARGIN && pos > offset) break;
        if (first && s.heading && pos > offset && top+2*step+13 > p.height-BODY_BOTTOM_MARGIN) break;
        unsigned stop = rich_line((canvas_t){0},doc,text,start,doc->length,left,0,width,choice);
        if (p.pixels) {
            int baseline = top + (s.heading ? 32 : (s.flags & RT_PRE) ? 23 : body.size);
            if (s.flags & (RT_PRE|RT_QUOTE|RT_CELL)) canvas_ink(p,left-10,top,2,step);
            if (cell) canvas_ink(p,left-10,top,width+10,1);
            if (first) rich_marker(p,s,left,baseline);
            rich_line(p,doc,text,start,stop,left,baseline,width,choice);
        }
        pos = stop;
        top += step;
        if (!(s.flags & RT_PRE)) while (pos < doc->length && text[pos] == ' ') ++pos;
        if (pos < doc->length && text[pos] == '\n') {
            ++pos;
            if (!(s.flags & (RT_PRE|RT_CELL))) top += s.heading ? 13 : PARAGRAPH_GAP;
        }
    }
    if (p.pixels) {
        page_header(p,header);
        apply_ink(p.pixels,choice[TYPE_INK]);
    }
    return pos;
}

void layout_figure_view(uint8_t *pixels, rich_bitmap_t image, unsigned tile, unsigned tiles,
                        reading_orientation_t orientation, unsigned battery)
{
    canvas_t p = canvas(pixels, orientation);
    memset(p.pixels,255,LAYOUT_PAGE_BYTES);
    unsigned width, height;
    fit_figure(image.width,image.height,p.width-26,p.height-98,&width,&height);
    int left = (p.width-width)/2;
    int top = (p.height+58-height)/2;
    if (tiles > 1) {
        unsigned col = tile%2, row = tile/2;
        unsigned x0 = image.width*col/2, y0 = image.height*row/2;
        for (unsigned y = 0; y < height; ++y)
            for (unsigned x = 0; x < width; ++x) {
                unsigned sy = y0+y*image.height/(2*height);
                unsigned sx = x0+x*image.width/(2*width);
                canvas_gray(p,left+x,top+y,(image.pixels[sy*image.width+sx]+8)/17);
            }
    } else paint_bitmap(p,image,left,top,width,height,false);
    const char *labels[] = {"Top left", "Top right", "Bottom left", "Bottom right"};
    page_header(p, &(book_header_t){.progress = tiles == 1 ? "Fit    Press to zoom" : labels[tile%4],
                                    .battery = battery});
}
