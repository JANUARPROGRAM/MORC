#ifndef MORC_UTIL_H
#define MORC_UTIL_H
#include <stddef.h>

void *morc_xmalloc(size_t n);
void *morc_xrealloc(void *p, size_t n);
char *morc_xstrdup(const char *s);
char *morc_xstrndup(const char *s, size_t n);

#endif
