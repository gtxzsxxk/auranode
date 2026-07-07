#include "string_utils.h"

#include <string.h>

void string_utf8_safe_copy(char *out, const char *in, size_t dest_size)
{
	if (out == NULL || in == NULL || dest_size == 0)
		return;

	if (dest_size == 1) {
		out[0] = '\0';
		return;
	}

	string_utf8_truncate_bytes(out, in, dest_size - 1);
}

void string_utf8_truncate_bytes(char *out, const char *in, size_t max_bytes)
{
	if (out == NULL || in == NULL)
		return;

	if (max_bytes == 0) {
		out[0] = '\0';
		return;
	}

	out[0] = '\0';

	size_t len = strlen(in);
	if (len > max_bytes)
		len = max_bytes;

	/* Walk back to a valid UTF-8 starting byte. */
	while (len > 0 && (in[len] & 0xC0) == 0x80)
		len--;

	memmove(out, in, len);
	out[len] = '\0';
}

bool string_is_basic_latin(const char *in)
{
	for (size_t i = 0; in[i] != '\0'; i++) {
		if ((unsigned char)in[i] > 0x7F)
			return false;
	}
	return true;
}

void string_utf8_truncate_width(char *out, const char *in, size_t dest_size,
				u8g2_t *u8g2, u8g2_uint_t max_width_px)
{
	if (dest_size == 0 || out == NULL)
		return;

	string_utf8_safe_copy(out, in, dest_size);

	if (u8g2 == NULL)
		return;

	/* u8g2_GetStrWidth handles UTF-8 byte strings. */
	while (out[0] != '\0' && u8g2_GetStrWidth(u8g2, out) > max_width_px) {
		string_utf8_truncate_bytes(out, out, strlen(out) - 1);
	}
}
