#pragma once
#include <stdbool.h>
#include <string.h>
#include <strings.h>

// Raw PDFs must be converted by the browser before they reach the card.
static inline bool prepared_pdf(const char *path)
{
    const char *ext = path ? strrchr(path, '.') : NULL;
    return ext && ext != path && !strcasecmp(ext, ".epb");
}

static inline bool document_name(const char *name)
{
    size_t n = strlen(name);
    return prepared_pdf(name) || (n > 5 && !strcasecmp(name+n-5, ".epub"));
}
