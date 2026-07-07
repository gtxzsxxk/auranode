#include "form_field.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

static int hex_value(char c)
{
	if (c >= '0' && c <= '9')
		return c - '0';
	if (c >= 'a' && c <= 'f')
		return c - 'a' + 10;
	if (c >= 'A' && c <= 'F')
		return c - 'A' + 10;
	return -1;
}

bool form_field_find(const char *body, const char *key, form_field_t *out)
{
	if (body == NULL || key == NULL || out == NULL)
		return false;

	size_t key_len = strlen(key);
	const char *p = body;

	while (*p != '\0') {
		const char *amp = strchr(p, '&');
		const char *end = amp ? amp : p + strlen(p);
		const char *eq = memchr(p, '=', end - p);

		if (eq != NULL && (size_t)(eq - p) == key_len &&
		    strncmp(p, key, key_len) == 0) {
			out->value = eq + 1;
			out->len = end - out->value;
			out->found = true;
			return true;
		}

		if (amp == NULL)
			break;
		p = amp + 1;
	}

	out->value = NULL;
	out->len = 0;
	out->found = false;
	return true;
}

bool form_field_decode(const form_field_t *field, char *out, size_t out_len)
{
	if (field == NULL || out == NULL || out_len == 0)
		return false;
	if (!field->found) {
		out[0] = '\0';
		return false;
	}

	size_t j = 0;
	for (size_t i = 0; i < field->len && j < out_len - 1; i++) {
		char c = field->value[i];
		if (c == '+') {
			out[j++] = ' ';
		} else if (c == '%' && i + 2 < field->len) {
			int hi = hex_value(field->value[i + 1]);
			int lo = hex_value(field->value[i + 2]);
			if (hi >= 0 && lo >= 0) {
				out[j++] = (char)((hi << 4) | lo);
				i += 2;
			} else {
				out[j++] = c;
			}
		} else {
			out[j++] = c;
		}
	}
	out[j] = '\0';
	return true;
}

bool form_field_len(const form_field_t *field, size_t *len)
{
	if (field == NULL || len == NULL)
		return false;
	if (!field->found)
		return false;

	*len = 0;
	for (size_t i = 0; i < field->len; i++) {
		char c = field->value[i];
		if (c == '+') {
			(*len)++;
		} else if (c == '%' && i + 2 < field->len) {
			int hi = hex_value(field->value[i + 1]);
			int lo = hex_value(field->value[i + 2]);
			if (hi >= 0 && lo >= 0) {
				(*len)++;
				i += 2;
			} else {
				(*len)++;
			}
		} else {
			(*len)++;
		}
	}
	return true;
}
