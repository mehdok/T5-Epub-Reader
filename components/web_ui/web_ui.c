#include "document_format.h"
#include "pdf_module.h"
#include "web_ui.h"
#include "book_files.h"
#include "storage_module.h"
#include "library_manager.h"
#include "epub_module.h"
#include "esp_heap_caps.h"
#include "esp_http_server.h"
#include "esp_timer.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define MAX_UPLOAD (32U * 1024 * 1024)
#define TEXT_LIMIT (512U * 1024)
#define CHUNK 8192
extern const char index_html[] asm("_binary_index_html_start");
static httpd_handle_t server;
static char host[16], host_port[19];
static bool card_ready;
static atomic_bool stopping;

static esp_err_t error(httpd_req_t *r, const char *status, const char *message)
{
    httpd_resp_set_status(r, status);
    httpd_resp_set_type(r, "text/plain; charset=utf-8");
    httpd_resp_sendstr(r, message);
    return ESP_FAIL; // Close on unread or partially read request bodies.
}

static bool path_header(httpd_req_t *r, const char *key, char *path)
{
    char encoded[3 * BOOK_NAME_BYTES + 1];
    strcpy(path, BOOK_DIR);
    return httpd_req_get_hdr_value_str(r, key, encoded, sizeof(encoded)) == ESP_OK &&
           book_decode_name(encoded, path + strlen(BOOK_DIR));
}

// Only operate on actual directory names, never FAT-generated short aliases.
static int inventory(httpd_req_t *r, const char *find, bool *found)
{
    DIR *dir = opendir(BOOK_DIR);
    if (!dir) return -1;
    struct dirent *entry;
    int count = 0;
    while ((entry = readdir(dir))) {
        if (entry->d_type == DT_DIR || !book_name_valid(entry->d_name)) continue;
        count++;
        if (find && !strcmp(entry->d_name, find)) *found = true;
        if (r) {
            char path[BOOK_PATH_SIZE], line[BOOK_PATH_SIZE + 32];
            struct stat st;
            snprintf(path, sizeof(path), BOOK_DIR "%s", entry->d_name);
            if (stat(path, &st) || !S_ISREG(st.st_mode)) continue;
            snprintf(line, sizeof(line), "%lld\t%s\n", (long long)st.st_size, entry->d_name);
            if (httpd_resp_sendstr_chunk(r, line) != ESP_OK) {
                count = -2;
                break;
            }
        }
    }
    closedir(dir);
    return count;
}

static esp_err_t upload(httpd_req_t *r, const char *dest)
{
    bool pdf = prepared_pdf(dest);
    if (!r->content_len || r->content_len > (pdf ? 128U*1024*1024 : MAX_UPLOAD))
        return error(r, "413 Payload Too Large", "Choose an EPUB up to 32 MiB or a prepared PDF up to 128 MiB.");
    char temp[80];
    snprintf(temp, sizeof(temp), BOOK_DIR ".upload-%lld.part", (long long)esp_timer_get_time());
    int fd = open(temp, O_WRONLY | O_CREAT | O_EXCL, 0600);
    if (fd < 0) return error(r, "500 Internal Server Error", "Cannot create a temporary file on the card.");
    char *buf = malloc(CHUNK);
    size_t left = r->content_len;
    bool ok = buf != NULL;
    while (ok && left && !atomic_load(&stopping)) {
        int n = httpd_req_recv(r, buf, left > CHUNK ? CHUNK : left);
        if (n <= 0 || write(fd, buf, n) != n) ok = false;
        else left -= n;
    }
    free(buf);
    if (ok && !left && fsync(fd)) ok = false;
    if (close(fd)) ok = false;
    if (!ok || left) {
        unlink(temp);
        return error(r, "500 Internal Server Error", "Transfer interrupted or card full.");
    }
    char *text = pdf ? NULL : heap_caps_malloc(TEXT_LIMIT, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    esp_err_t result = pdf ? (pdf_probe(temp,true,NULL) ? ESP_OK : ESP_FAIL) :
                       text ? epub_read_chapter(temp, 0, text, TEXT_LIMIT) : ESP_ERR_NO_MEM;
    free(text);
    if (result != ESP_OK) {
        unlink(temp);
        return error(r, "422 Unprocessable Content", pdf ? "Invalid prepared PDF or unreadable first page." : "Cannot open the first EPUB chapter.");
    }
    if (atomic_load(&stopping) || rename(temp, dest)) {
        unlink(temp);
        return error(r, "500 Internal Server Error", "Could not finish saving the book.");
    }
    return httpd_resp_sendstr(r, "Saved");
}

static esp_err_t download(httpd_req_t *r, const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return error(r, "404 Not Found", "Book unavailable.");
    httpd_resp_set_type(r, prepared_pdf(path) ? "application/octet-stream" : "application/epub+zip");
    char *buf = malloc(CHUNK);
    esp_err_t result = ESP_FAIL;
    while (buf && !atomic_load(&stopping)) {
        size_t n = fread(buf, 1, CHUNK, f);
        if (!n) {
            if (feof(f) && !ferror(f)) result = httpd_resp_send_chunk(r, NULL, 0);
            break;
        }
        if (httpd_resp_send_chunk(r, buf, n) != ESP_OK) break;
    }
    free(buf);
    fclose(f);
    return result;
}

extern const char prepare_js[] asm("_binary_prepare_js_start");
extern const char license_text[] asm("_binary_LICENSE_start");
extern const uint8_t pdf_start[] asm("_binary_pdf_min_mjs_gz_start");
extern const uint8_t pdf_end[] asm("_binary_pdf_min_mjs_gz_end");
extern const uint8_t worker_start[] asm("_binary_pdf_worker_min_mjs_gz_start");
extern const uint8_t worker_end[] asm("_binary_pdf_worker_min_mjs_gz_end");

extern const char license_end[] asm("_binary_LICENSE_end");

static esp_err_t asset(httpd_req_t *req)
{
    if (!strcmp(req->uri, "/LICENSE")) {
        httpd_resp_set_type(req, "text/plain");
        return httpd_resp_send(req,license_text,license_end-license_text);
    }
    httpd_resp_set_type(req, "text/javascript");
    if (!strcmp(req->uri, "/prepare.js")) {
        httpd_resp_set_hdr(req, "Cache-Control", "no-store");
        return httpd_resp_sendstr(req, prepare_js);
    }
    bool worker = !strcmp(req->uri, "/pdf.worker.mjs");
    const uint8_t *start = worker ? worker_start : pdf_start;
    const uint8_t *end = worker ? worker_end : pdf_end;
    httpd_resp_set_hdr(req, "Content-Encoding", "gzip");
    httpd_resp_set_hdr(req, "Cache-Control", "max-age=3600");
    return httpd_resp_send(req, (const char *)start, end-start);
}

static esp_err_t serve(httpd_req_t *r)
{
    char request_host[32], marker[8];
    if (atomic_load(&stopping) ||
        httpd_req_get_hdr_value_str(r, "Host", request_host, sizeof(request_host)) != ESP_OK ||
        (strcmp(request_host, host) && strcmp(request_host, host_port))) return error(r, "403 Forbidden", "Use the address shown on the reader.");
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    httpd_resp_set_hdr(r, "X-Frame-Options", "DENY");
    httpd_resp_set_hdr(r, "X-Content-Type-Options", "nosniff");
    if (!strcmp(r->uri, "/")) {
        httpd_resp_set_type(r, "text/html; charset=utf-8");
        return httpd_resp_sendstr(r, index_html);
    }
    if (!strcmp(r->uri,"/prepare.js") || !strcmp(r->uri,"/pdf.mjs") ||
        !strcmp(r->uri,"/pdf.worker.mjs") || !strcmp(r->uri,"/LICENSE")) return asset(r);
    if (httpd_req_get_hdr_value_str(r, "X-Reader", marker, sizeof(marker)) != ESP_OK ||
        strcmp(marker, "1")) return error(r, "403 Forbidden", "Use the library page.");
    if (!card_ready) {
        return error(r, "503 Service Unavailable",
                     "microSD unavailable. Exit Wi-Fi, insert a FAT32 card, rescan, then start Wi-Fi again.");
    }
    if (!strcmp(r->uri, "/books")) {
        httpd_resp_set_type(r, "text/plain; charset=utf-8");
        int count = inventory(r, NULL, NULL);
        if (count == -1) return error(r, "503 Service Unavailable", "Cannot read the books folder.");
        return count < 0 ? ESP_FAIL : httpd_resp_send_chunk(r, NULL, 0);
    }
    char path[BOOK_PATH_SIZE], dest[BOOK_PATH_SIZE];
    if (!path_header(r, "X-Book", path)) return error(r, "400 Bad Request", "Invalid book filename.");
    bool adding = !strcmp(r->uri, "/upload");
    bool found = false;
    if (!adding && inventory(NULL, path + strlen(BOOK_DIR), &found) < 0)
        return error(r, "503 Service Unavailable", "Card unavailable.");
    if (!adding && !found) return error(r, "404 Not Found", "Book no longer exists.");
    if (!strcmp(r->uri, "/download")) return download(r, path);
    if (!strcmp(r->uri, "/delete")) {
        library_invalidate(path);
        if (unlink(path)) return error(r, "500 Internal Server Error", "Could not delete the book.");
        return httpd_resp_sendstr(r, "Deleted");
    }
    if (adding) {
        strcpy(dest, path);
    } else if (!path_header(r, "X-New-Name", dest)) {
        return error(r, "400 Bad Request", "Invalid new filename.");
    }
    struct stat st;
    if (stat(dest, &st) == 0 || errno != ENOENT)
        return error(r, "409 Conflict", "That filename is already in use or unavailable.");
    if (adding) return upload(r, dest);
    if (prepared_pdf(path)!=prepared_pdf(dest)) return error(r,"400 Bad Request","Keep the original file type.");
    library_invalidate(path);
    if (rename(path, dest)) return error(r, "500 Internal Server Error", "Could not rename the book.");
    return httpd_resp_sendstr(r, "Renamed");
}

esp_err_t web_ui_start(const char *address, bool storage_ready)
{
    if (server) return ESP_ERR_INVALID_STATE;
    snprintf(host, sizeof(host), "%s", address);
    snprintf(host_port, sizeof(host_port), "%s:80", address);
    card_ready = storage_ready;
    atomic_store(&stopping, false);
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.stack_size = 16384;
    config.max_uri_handlers = 10;
    config.max_open_sockets = 4;
    config.lru_purge_enable = true;
    config.recv_wait_timeout = 5;
    config.send_wait_timeout = 5;
    esp_err_t err = httpd_start(&server, &config);
    if (err != ESP_OK) return err;
    const char *routes[] = {"/", "/books", "/download", "/prepare.js", "/pdf.mjs", "/pdf.worker.mjs", "/LICENSE", "/upload", "/rename", "/delete"};
    for (unsigned i = 0; i < sizeof(routes) / sizeof(*routes); ++i) {
        httpd_uri_t route = {.uri = routes[i], .method = i < 7 ? HTTP_GET : HTTP_POST, .handler = serve};
        err = httpd_register_uri_handler(server, &route);
        if (err != ESP_OK) {
            web_ui_stop();
            return err;
        }
    }
    return ESP_OK;
}

esp_err_t web_ui_stop(void)
{
    if (!server) return ESP_OK;
    atomic_store(&stopping, true);
    esp_err_t err = httpd_stop(server);
    if (err == ESP_OK) server = NULL;
    return err;
}
