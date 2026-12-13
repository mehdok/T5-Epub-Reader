#include "settings.h"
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
    puts("Checkpoint recovery passed");

    reader_session_t state = settings_load_session();
    assert(state.resume_on_boot && state.sleep_seconds == 120);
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
    assert(boot.reading && boot.resume_on_boot && boot.sleep_seconds == 120);
    assert(!strcmp(boot.path, "other.epub"));
    assert(settings_load(boot.path).chapter == 7);
    puts("Multi-book progress and session recovery passed");
}
