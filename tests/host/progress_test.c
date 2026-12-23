#include "settings.h"
#include "esp_rom_crc.h"
#include <stddef.h>
#include <assert.h>
#include <dirent.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    const char *path = "sample.epub";
    assert(settings_load(path).offset == 0);
    assert(settings_save(path, (location_t){1, 23}) == ESP_OK);
    assert(settings_save(path, (location_t){2, 45}) == ESP_OK);
    assert(settings_load(path).offset == 45);
    DIR *dir = opendir("reader");
    assert(dir);
    struct dirent *entry;
    while ((entry = readdir(dir))) {
        if (strstr(entry->d_name, ".rd0")) {
            char name[64];
            snprintf(name, sizeof(name), "reader/%.32s", entry->d_name);
            FILE *file = fopen(name, "wb");
            assert(file);
            fputs("torn", file);
            fclose(file);
        }
    }
    closedir(dir);
    assert(settings_load(path).offset == 23);
    assert(settings_load("other.epub").offset == 0);
    assert(settings_saved_chapter(path) == 2);
    assert(settings_saved_chapter("first.epub") == 0);
    assert(settings_save("first.epub", (location_t){0, 0}) == ESP_OK);
    assert(settings_saved_chapter("first.epub") == 1);
    puts("Checkpoint recovery passed");

    reader_session_t state = settings_load_session();
    assert(state.resume_on_boot && state.sleep_seconds == 10);
    assert(!state.reading && !state.path[0]);
    strcpy(state.path, path);
    state.reading = 1;
    assert(settings_save_session(&state) == ESP_OK);
    reader_session_t boot = settings_load_session();
    assert(boot.reading && !strcmp(boot.path, path));
    assert(settings_load(boot.path).offset == 23);

    strcpy(state.path, "other.epub");
    assert(settings_save(state.path, (location_t){7, 101}) == ESP_OK);
    assert(settings_save_session(&state) == ESP_OK);
    boot = settings_load_session();
    assert(boot.reading && !strcmp(boot.path, "other.epub"));
    assert(settings_load(boot.path).offset == 101);
    assert(settings_load(path).offset == 23);

    state.reading = 0;
    state.resume_on_boot = 0;
    state.sleep_seconds = 0;
    assert(settings_save_session(&state) == ESP_OK);
    boot = settings_load_session();
    assert(!boot.reading && !boot.resume_on_boot && !boot.sleep_seconds);
    assert(!strcmp(boot.path, "other.epub"));
    // Third session write uses slot 1. Damage the payload without truncating it.
    FILE *bad = fopen("reader/session.rd1", "r+b");
    assert(bad && fseek(bad, 8, SEEK_SET) == 0);
    fputc('X', bad);
    fclose(bad);
    boot = settings_load_session();
    assert(boot.reading && boot.resume_on_boot && boot.sleep_seconds == 10);
    assert(!strcmp(boot.path, "other.epub"));
    assert(settings_load(boot.path).chapter == 7);
    puts("Multi-book progress and session recovery passed");

    typedef struct {
        uint32_t version, sequence;
        struct { char path[280]; uint32_t reading, resume_on_boot, sleep_seconds; } session;
        uint32_t crc;
    } legacy_record_t;
    legacy_record_t old = {.version = 1, .sequence = 5};
    memcpy(&old.session, &boot, sizeof(old.session));
    old.session.sleep_seconds = 120;
    old.crc = esp_rom_crc32_le(0, (const uint8_t *)&old, offsetof(legacy_record_t, crc));
    FILE *legacy = fopen("reader/session.rd1", "wb");
    assert(legacy && fwrite(&old, sizeof(old), 1, legacy) == 1);
    assert(fclose(legacy) == 0);
    boot = settings_load_session();
    assert(boot.sleep_seconds == 10 && !strcmp(boot.path, "other.epub"));
    assert(settings_load(boot.path).offset == 101);
    assert(!boot.menu_refresh && !boot.partial_limit);
    assert(boot.page_refresh == PAGE_FULL && boot.page_limit == 10);
    old.version = 2;
    old.crc = esp_rom_crc32_le(0, (const uint8_t *)&old, offsetof(legacy_record_t, crc));
    legacy = fopen("reader/session.rd1", "wb");
    assert(legacy && fwrite(&old, sizeof(old), 1, legacy) == 1 && !fclose(legacy));
    boot = settings_load_session();
    assert(boot.sleep_seconds == 120 && boot.reading && !strcmp(boot.path, "other.epub"));
    assert(boot.page_refresh == PAGE_FULL && boot.page_limit == 10);
    boot.menu_refresh = MENU_REDUCED;
    boot.partial_limit = 5;
    assert(settings_save_session(&boot) == ESP_OK);
    assert(settings_load_session().sleep_seconds == 120);
    boot = settings_load_session();
    assert(boot.menu_refresh == MENU_REDUCED && boot.partial_limit == 5);
    assert(settings_load(boot.path).offset == 101);
    assert(rename("reader", "backup") == 0);
    FILE *blocked = fopen("reader", "wb");
    assert(blocked && !fclose(blocked));
    boot.menu_refresh = MENU_FULL;
    assert(settings_save_session(&boot) == ESP_FAIL);
    assert(remove("reader") == 0 && rename("backup", "reader") == 0);
    assert(settings_load_session().menu_refresh == MENU_REDUCED);
    assert(settings_save_session(&boot) == ESP_OK && settings_load_session().menu_refresh == MENU_FULL);
    boot.menu_refresh = MENU_FAST;
    assert(settings_save_session(&boot) == ESP_OK && settings_load_session().menu_refresh == MENU_FAST);
    typedef struct {
        uint32_t version, sequence;
        char path[280];
        uint32_t reading, resume_on_boot, sleep_seconds, menu_refresh, partial_limit, crc;
    } v3_record_t;
    v3_record_t v3 = {3, 101, "other.epub", 1, 1, 30, MENU_FAST, 5, 0};
    v3.crc = esp_rom_crc32_le(0, (const uint8_t *)&v3, offsetof(v3_record_t, crc));
    legacy = fopen("reader/session.rd1", "wb");
    assert(legacy && fwrite(&v3, sizeof(v3), 1, legacy) == 1 && !fclose(legacy));
    boot = settings_load_session();
    assert(boot.reading && boot.sleep_seconds == 30 && settings_load(boot.path).offset == 101);
    assert(boot.menu_refresh == MENU_FAST && boot.partial_limit == 5);
    assert(boot.page_refresh == PAGE_FULL && boot.page_limit == 10);
    boot.page_refresh = PAGE_FAST;
    boot.page_limit = 20;
    assert(settings_save_session(&boot) == ESP_OK);
    boot = settings_load_session();
    assert(boot.page_refresh == PAGE_FAST && boot.page_limit == 20 && boot.partial_limit == 5);
    typedef struct {
        uint32_t version, sequence;
        char path[280];
        uint32_t reading, resume_on_boot, sleep_seconds, menu_refresh, partial_limit;
        uint32_t page_refresh, page_limit, crc;
    } v4_record_t;
    v4_record_t v4 = {4, 103, "other.epub", 1, 1, 30, MENU_FAST, 5, PAGE_FAST, 20, 0};
    v4.crc = esp_rom_crc32_le(0, (const uint8_t *)&v4, offsetof(v4_record_t, crc));
    legacy = fopen("reader/session.rd1", "wb");
    assert(legacy && fwrite(&v4, sizeof(v4), 1, legacy) == 1 && !fclose(legacy));
    boot = settings_load_session();
    const reading_style_t defaults = READING_DEFAULTS, custom = {5, 2, 1, 2, 2, 3};
    assert(!memcmp(boot.style, defaults, sizeof(defaults)));
    assert(boot.page_refresh == PAGE_FAST && boot.page_limit == 20 && boot.partial_limit == 5);
    memcpy(boot.style, custom, sizeof(custom));
    assert(settings_save_session(&boot) == ESP_OK);
    boot = settings_load_session();
    assert(!memcmp(boot.style, custom, sizeof(custom)) && settings_load(boot.path).offset == 101);
    boot.style[TYPE_SIZE] = 3;
    assert(settings_save_session(&boot) == ESP_FAIL);
    boot = settings_load_session();
    assert(!memcmp(boot.style, custom, sizeof(custom)));
    typedef struct {
        uint32_t version, sequence;
        uint8_t payload[offsetof(reader_session_t, library)];
        uint32_t crc;
    } v5_record_t;
    v5_record_t v5 = {.version=5, .sequence=105};
    memcpy(v5.payload, &boot, sizeof(v5.payload));
    v5.crc = esp_rom_crc32_le(0, (const uint8_t *)&v5, offsetof(v5_record_t, crc));
    legacy = fopen("reader/session.rd1", "wb");
    assert(legacy && fwrite(&v5, sizeof(v5), 1, legacy) == 1 && !fclose(legacy));
    boot = settings_load_session();
    assert(!boot.library.grid && !boot.library.dither && !boot.library.hide_progress);
    assert(boot.library.order == LIBRARY_FILENAME && !memcmp(boot.style, custom, sizeof(custom)));
    boot.library = (library_preferences_t){1, 1, LIBRARY_AUTHOR, 1};
    assert(settings_save_session(&boot) == ESP_OK);
    reader_session_t restored = settings_load_session();
    assert(!memcmp(&boot, &restored, sizeof(boot)) && settings_load(boot.path).offset == 101);
    typedef struct {
        uint32_t version, sequence;
        uint8_t payload[offsetof(reader_session_t, orientation)];
        uint32_t crc;
    } v6_record_t;
    v6_record_t v6 = {.version=6, .sequence=107};
    boot.library.grid = 0; // Distinguish the v6 record from the preceding slot.
    memcpy(v6.payload, &boot, sizeof(v6.payload));
    v6.crc = esp_rom_crc32_le(0, (const uint8_t *)&v6, offsetof(v6_record_t, crc));
    legacy = fopen("reader/session.rd1", "wb");
    assert(legacy && fwrite(&v6, sizeof(v6), 1, legacy) == 1 && !fclose(legacy));
    restored = settings_load_session();
    assert(restored.orientation == PORTRAIT && !memcmp(&boot, &restored, sizeof(boot)));
    for (unsigned i = LANDSCAPE_LEFT; i < ORIENTATION_COUNT; ++i) {
        boot.orientation = i;
        assert(settings_save_session(&boot) == ESP_OK);
        assert(settings_load_session().orientation == i && settings_load(boot.path).offset == 101);
    }
    boot.orientation = ORIENTATION_COUNT;
    assert(settings_save_session(&boot) == ESP_FAIL);
    boot = settings_load_session();
    boot.library.order = LIBRARY_ORDER_COUNT;
    assert(settings_save_session(&boot) == ESP_FAIL);
    typedef struct {
        uint32_t version, sequence;
        uint8_t payload[offsetof(reader_session_t, header)];
        uint32_t crc;
    } v7_record_t;
    boot = settings_load_session();
    boot.orientation = LANDSCAPE_LEFT;
    v7_record_t v7 = {.version=7, .sequence=111};
    memcpy(v7.payload, &boot, sizeof(v7.payload));
    v7.crc = esp_rom_crc32_le(0, (const uint8_t *)&v7, offsetof(v7_record_t, crc));
    legacy = fopen("reader/session.rd1", "wb");
    assert(legacy && fwrite(&v7, sizeof(v7), 1, legacy) == 1 && !fclose(legacy));
    restored = settings_load_session();
    assert(restored.orientation == LANDSCAPE_LEFT && !restored.header.title &&
           restored.header.progress == PROGRESS_CHAPTER && restored.header.battery == BATTERY_BARS);
    boot.header = (header_preferences_t){PROGRESS_PAGES, BATTERY_VOLTAGE, 1};
    assert(settings_save_session(&boot) == ESP_OK);
    restored = settings_load_session();
    boot.header = header_preferences(true);
    assert(!memcmp(&boot, &restored, sizeof(boot)));
    boot.header = header_preferences(false);
    assert(settings_save_session(&boot) == ESP_OK);
    restored = settings_load_session();
    assert(!memcmp(&boot, &restored, sizeof(boot)));
    boot.header.battery = BATTERY_COUNT;
    assert(settings_save_session(&boot) == ESP_FAIL);
    typedef struct {
        uint32_t version, sequence;
        uint8_t payload[offsetof(reader_session_t, hide_busy)];
        uint32_t crc;
    } v8_record_t;
    boot = settings_load_session();
    boot.header.title = 0;
    v8_record_t v8 = {.version=8, .sequence=115};
    memcpy(v8.payload, &boot, sizeof(v8.payload));
    v8.crc = esp_rom_crc32_le(0, (const uint8_t *)&v8, offsetof(v8_record_t, crc));
    legacy = fopen("reader/session.rd1", "wb");
    assert(legacy && fwrite(&v8, sizeof(v8), 1, legacy) == 1 && !fclose(legacy));
    restored = settings_load_session();
    assert(!restored.hide_busy && !memcmp(&boot, &restored, sizeof(boot)));
    boot.hide_busy = 1;
    assert(settings_save_session(&boot) == ESP_OK && settings_load_session().hide_busy);
    boot.hide_busy = 2;
    assert(settings_save_session(&boot) == ESP_FAIL);
    typedef struct {
        uint32_t version, sequence;
        uint8_t payload[offsetof(reader_session_t, pdf_orientation)];
        uint32_t crc;
    } v9_record_t;
    boot=settings_load_session();
    v9_record_t v9={.version=9,.sequence=119};
    memcpy(v9.payload,&boot,sizeof(v9.payload));
    v9.crc=esp_rom_crc32_le(0,(const uint8_t *)&v9,offsetof(v9_record_t,crc));
    legacy=fopen("reader/session.rd1","wb");
    assert(legacy && fwrite(&v9,sizeof(v9),1,legacy)==1 && !fclose(legacy));
    restored=settings_load_session();
    assert(!restored.pdf_orientation && !memcmp(&boot,&restored,sizeof(boot)));
    for (unsigned i=0;i<ORIENTATION_COUNT;i++) {
        boot.pdf_orientation=i+1;
        assert(settings_save_session(&boot)==ESP_OK);
        restored=settings_load_session();
        assert(restored.pdf_orientation==i+1 && restored.orientation==boot.orientation);
    }
    boot.pdf_orientation=ORIENTATION_COUNT+1;
    assert(settings_save_session(&boot)==ESP_FAIL);
    puts("Session migration, display preferences and failed save retry passed");
}
