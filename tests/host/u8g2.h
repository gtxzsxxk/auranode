#ifndef U8G2_H
#define U8G2_H

#include <stdint.h>

typedef struct u8g2_struct u8g2_t;
typedef uint16_t u8g2_uint_t;

u8g2_uint_t u8g2_GetStrWidth(u8g2_t *u8g2, const char *s);

#endif /* U8G2_H */
