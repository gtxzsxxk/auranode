#include "string_utils.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

/* Host stub for u8g2_GetStrWidth; not exercised by these tests. */
u8g2_uint_t u8g2_GetStrWidth(u8g2_t *u8g2, const char *s)
{
	(void)u8g2;
	(void)s;
	return 0;
}

static void test_zero_max_bytes(void)
{
	char dummy = 0xAA;
	string_utf8_truncate_bytes(&dummy, "hello", 0);
	assert((unsigned char)dummy == 0xAA);
}

static void test_empty_source(void)
{
	char buf[16] = {0xAA};
	string_utf8_truncate_bytes(buf, "", sizeof(buf));
	assert(buf[0] == '\0');
}

static void test_truncation(void)
{
	char buf[6] = {0};
	/* "hello" fits, including NUL */
	string_utf8_truncate_bytes(buf, "hello", sizeof(buf) - 1);
	assert(strcmp(buf, "hello") == 0);

	/* "hello!" does not fit with NUL */
	memset(buf, 0, sizeof(buf));
	string_utf8_truncate_bytes(buf, "hello!", sizeof(buf) - 1);
	assert(strcmp(buf, "hello") == 0);
}

int main(void)
{
	test_zero_max_bytes();
	test_empty_source();
	test_truncation();
	printf("test_string_utils: OK\n");
	return 0;
}
