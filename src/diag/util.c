#include "morc/util.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void oom(void) {
    fputs("morc: kehabisan memori\n", stderr);
    exit(2);
}

void *morc_xmalloc(size_t n) {
    void *p = malloc(n ? n : 1);
    if (!p) oom();
    return p;
}

void *morc_xrealloc(void *p, size_t n) {
    void *q = realloc(p, n ? n : 1);
    if (!q) oom();
    return q;
}

char *morc_xstrndup(const char *s, size_t n) {
    char *d = morc_xmalloc(n + 1);
    memcpy(d, s, n);
    d[n] = '\0';
    return d;
}

char *morc_xstrdup(const char *s) { return morc_xstrndup(s, strlen(s)); }
