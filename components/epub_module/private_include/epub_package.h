#pragma once
#include "epub_xml.h"
#include "epub_zip.h"

esp_err_t epub_package_read(epub_zip_t *zip, char *path, char **xml, size_t *size);
esp_err_t epub_resolve_path(const char *base, epub_span_t ref, char *out);
