#pragma once
#include "pdf_module.h"
unsigned pdf_last_stop(unsigned rows, pdf_view_t v, bool header);
void pdf_viewport(uint8_t *dst, const uint8_t *src, unsigned rows, pdf_view_t v, bool header);
