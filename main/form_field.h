#ifndef FORM_FIELD_H
#define FORM_FIELD_H

#include <stdbool.h>
#include <stddef.h>

typedef struct {
	const char *value;
	size_t len;
	bool found;
} form_field_t;

bool form_field_find(const char *body, const char *key, form_field_t *out);
bool form_field_decode(const form_field_t *field, char *out, size_t out_len);
bool form_field_len(const form_field_t *field, size_t *len);

#endif /* FORM_FIELD_H */
