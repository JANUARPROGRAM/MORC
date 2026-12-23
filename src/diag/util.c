#include "morc/limits.h"
#include "morc/util.h"
#include <stdint.h>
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

void *morc_xrealloc_array(void *p, size_t n, size_t size) {
    if (size != 0 && n > SIZE_MAX / size) {
        fputs("morc: ukuran alokasi terlalu besar\n", stderr);
        exit(2);
    }
    return morc_xrealloc(p, n * size);
}

size_t morc_grow_cap(size_t cap, size_t need, size_t min_cap) {
    size_t nc = cap ? cap : (min_cap ? min_cap : 1);
    while (nc < need) {
        if (nc > SIZE_MAX / 2) {
            fputs("morc: ukuran buffer terlalu besar\n", stderr);
            exit(2);
        }
        nc *= 2;
    }
    return nc;
}

size_t morc_env_limit(const char *name, size_t def) {
    const char *v = getenv(name);
    if (!v || !*v) return def;
    char *end;
    unsigned long long x = strtoull(v, &end, 10);
    if (*end != '\0' || x == 0 || x > (unsigned long long)(SIZE_MAX / 2)) return def;
    return (size_t)x;
}

unsigned char *morc_read_file_limited(const char *path, size_t max, size_t *len, int *err) {
    *err = 0;
    FILE *f = fopen(path, "rb");
    if (!f) { *err = 1; return NULL; }
    size_t cap = 4096, n = 0;
    unsigned char *buf = malloc(cap);
    if (!buf) { fclose(f); *err = 3; return NULL; }
    for (;;) {
        size_t room = cap - n - 1;
        size_t r = fread(buf + n, 1, room, f);
        n += r;
        if (n > max) { *err = 2; free(buf); fclose(f); return NULL; }
        if (r < room) {
            if (ferror(f)) { *err = 4; free(buf); fclose(f); return NULL; }
            break; /* EOF */
        }
        /* buffer penuh: perbesar, dibatasi agar tidak melebihi max + 2 */
        size_t want = cap * 2;
        if (cap > SIZE_MAX / 2 || want > max + 2) want = max + 2;
        if (want <= cap) { /* sudah di batas dan masih ada data: melebihi */
            *err = 2; free(buf); fclose(f); return NULL;
        }
        unsigned char *nb = realloc(buf, want);
        if (!nb) { *err = 3; free(buf); fclose(f); return NULL; }
        buf = nb;
        cap = want;
    }
    fclose(f);
    buf[n] = '\0';
    *len = n;
    return buf;
}
