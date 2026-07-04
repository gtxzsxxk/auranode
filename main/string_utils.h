#ifndef STRING_UTILS_H
#define STRING_UTILS_H

#include "u8g2.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

void string_utf8_truncate_bytes(char *out, const char *in, size_t max_bytes);
void string_utf8_truncate_width(char *out, const char *in, size_t dest_size,
				u8g2_t *u8g2, u8g2_uint_t max_width_px);
bool string_is_basic_latin(const char *in);
void string_utf8_safe_copy(char *out, const char *in, size_t dest_size);

#endif /* STRING_UTILS_H */
