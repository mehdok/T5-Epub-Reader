#include "settings.h"
#include "esp_rom_crc.h"
#include <stddef.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <inttypes.h>
#include <errno.h>

#ifndef READER_PROGRESS_DIR
#define READER_PROGRESS_DIR "/sdcard/reader"
#endif

// Each checkpoint replaces only the older slot. A torn write fails the CRC.
typedef struct {
    uint32_t version, key, sequence;
    location_t location;
    uint32_t crc;
} record_t;

static uint32_t book_key(const char *path)
{
    struct stat info;
    uint32_t key = esp_rom_crc32_le(0, (const uint8_t *)path, strlen(path));
    if (stat(path, &info) == 0) {
        uint32_t identity[] = {(uint32_t)info.st_size, (uint32_t)info.st_mtime};
        key = esp_rom_crc32_le(key, (const uint8_t *)identity, sizeof(identity));
    }
    return key;
}

static uint32_t checksum(const record_t *record)
{
    return esp_rom_crc32_le(0, (const uint8_t *)record, offsetof(record_t, crc));
}

static FILE *open_slot(uint32_t key, unsigned slot, const char *mode)
{
    char name[48];
    snprintf(name, sizeof(name), READER_PROGRESS_DIR "/%08" PRIx32 ".rd%u", key, slot);
    return fopen(name, mode);
}

static record_t latest(uint32_t key)
{
    record_t best = {.version = 1, .key = key};
    for (unsigned slot = 0; slot < 2; ++slot) {
        FILE *file = open_slot(key, slot, "rb");
        if (!file) continue;
        record_t r;
        if (fread(&r, sizeof(r), 1, file) == 1 && r.version == 1 && r.key == key &&
            r.crc == checksum(&r) && r.sequence > best.sequence) best = r;
        fclose(file);
    }
    return best;
}

unsigned settings_saved_chapter(const char *path)
{
    record_t r = latest(book_key(path));
    return r.sequence ? r.location.chapter + 1 : 0;
}

location_t settings_load(const char *path)
{
    return latest(book_key(path)).location;
}

static esp_err_t write_record(FILE *file, const void *record, size_t size)
{
    if (!file) return ESP_FAIL;
    int ok = fwrite(record, size, 1, file) == 1 && fflush(file) == 0 && fsync(fileno(file)) == 0;
    if (fclose(file)) ok = 0;
    return ok ? ESP_OK : ESP_FAIL;
}

esp_err_t settings_save(const char *path, location_t location)
{
    if (mkdir(READER_PROGRESS_DIR, 0755) != 0 && errno != EEXIST) return ESP_FAIL;
    record_t r = latest(book_key(path));
    if (r.sequence && r.location.chapter == location.chapter && r.location.offset == location.offset)
        return ESP_OK;
    r.location = location;
    r.sequence++;
    r.crc = checksum(&r);
    return write_record(open_slot(r.key, r.sequence % 2, "wb"), &r, sizeof(r));
}

// Keep session records separate so existing per-book checkpoints remain valid.
typedef struct {
    uint32_t version, sequence;
    reader_session_t session;
    uint32_t crc;
} session_record_t;

static uint32_t session_checksum(const session_record_t *r)
{
    return esp_rom_crc32_le(0, (const uint8_t *)r, offsetof(session_record_t, crc));
}

static FILE *session_slot(unsigned slot, const char *mode)
{
    return fopen(slot ? READER_PROGRESS_DIR "/session.rd1" : READER_PROGRESS_DIR "/session.rd0", mode);
}

enum { SESSION_VERSION = 10, DEFAULT_SLEEP_SECONDS = 10 };

static bool valid_library(const library_preferences_t *v)
{
    return v->grid <= 1 && v->dither <= 1 && v->order < LIBRARY_ORDER_COUNT && v->hide_progress <= 1;
}

static bool read_session(FILE *file, session_record_t *r)
{
    // Versions 1 and 2 ended at sleep_seconds, immediately followed by CRC.
    const size_t prefix = offsetof(session_record_t, session.menu_refresh);
    if (fread(r, 1, prefix, file) != prefix || !r->version || r->version > SESSION_VERSION)
        return false;
    // Each version appended fields immediately before the trailing CRC.
    static const size_t sizes[SESSION_VERSION + 1] = {
        [1] = offsetof(session_record_t, session.menu_refresh),
        [2] = offsetof(session_record_t, session.menu_refresh),
        [3] = offsetof(session_record_t, session.page_refresh),
        [4] = offsetof(session_record_t, session.style),
        [5] = offsetof(session_record_t, session.library),
        [6] = offsetof(session_record_t, session.orientation),
        [7] = offsetof(session_record_t, session.header),
        [8] = offsetof(session_record_t, session.hide_busy),
        [9] = offsetof(session_record_t, session.pdf_orientation),
        [10] = offsetof(session_record_t, crc),
    };
    size_t size = sizes[r->version];
    uint8_t *bytes = (uint8_t *)r;
    if (fread(bytes + prefix, 1, size - prefix, file) != size - prefix ||
        fread(&r->crc, sizeof(r->crc), 1, file) != 1 ||
        r->crc != esp_rom_crc32_le(0, bytes, size)) return false;
    if (r->version < 4) r->session.page_limit = 10;
    if (r->version < 5) {
        const reading_style_t defaults = READING_DEFAULTS;
        memcpy(r->session.style, defaults, sizeof(defaults));
    }
    const reader_session_t *s = &r->session;
    return s->pdf_orientation <= ORIENTATION_COUNT && s->hide_busy <= 1 && header_valid(s->header) && s->orientation < ORIENTATION_COUNT &&
           valid_library(&s->library) && style_valid(s->style) && !s->path[sizeof(s->path) - 1] && s->sleep_seconds <= 3600 &&
           s->reading <= 1 && s->resume_on_boot <= 1 && s->menu_refresh <= MENU_FAST &&
           (s->partial_limit == 0 || s->partial_limit == 1 || s->partial_limit == 3 ||
            s->partial_limit == 5 || s->partial_limit == 10) &&
           s->page_refresh <= PAGE_FAST &&
           (s->page_limit == 1 || s->page_limit == 3 || s->page_limit == 5 ||
            s->page_limit == 10 || s->page_limit == 20);
}

static session_record_t latest_session(void)
{
    session_record_t best = {
        .version = SESSION_VERSION,
        .session = {.resume_on_boot = 1, .sleep_seconds = DEFAULT_SLEEP_SECONDS, .page_limit = 10,
                    .style = READING_DEFAULTS},
    };
    for (unsigned slot = 0; slot < 2; ++slot) {
        FILE *file = session_slot(slot, "rb");
        if (!file) continue;
        session_record_t r = {0};
        if (read_session(file, &r) && r.sequence > best.sequence) best = r;
        fclose(file);
    }
    return best;
}

reader_session_t settings_load_session(void)
{
    session_record_t r = latest_session();
    // Only migrate the original two-minute default. A later selection of
    // 120 seconds in Settings must survive reboot.
    if (r.version == 1 && r.session.sleep_seconds == 120)
        r.session.sleep_seconds = DEFAULT_SLEEP_SECONDS;
    // Collapse legacy percentage, totals and title preferences without losing the session.
    r.session.header = header_preferences(r.session.header.progress != PROGRESS_HIDDEN);
    return r.session;
}

esp_err_t settings_save_session(const reader_session_t *session)
{
    if (mkdir(READER_PROGRESS_DIR, 0755) != 0 && errno != EEXIST) return ESP_FAIL;
    if (session->pdf_orientation > ORIENTATION_COUNT || session->hide_busy > 1 || !header_valid(session->header) || session->orientation >= ORIENTATION_COUNT ||
        !valid_library(&session->library) || !style_valid(session->style)) return ESP_FAIL;
    session_record_t r = latest_session();
    if (r.version == SESSION_VERSION && r.sequence && memcmp(&r.session, session, sizeof(*session)) == 0) return ESP_OK;
    r.version = SESSION_VERSION;
    r.session = *session;
    r.sequence++;
    r.crc = session_checksum(&r);
    return write_record(session_slot(r.sequence % 2, "wb"), &r, sizeof(r));
}
