#include "morc/sqlscan.h"
#include "morc/util.h"
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

static int idstart(int c) { return isalpha(c) || c == '_'; }
static int idchar(int c) { return isalnum(c) || c == '_'; }

int sql_scan_params(const char *s, char ***names, size_t *n, size_t *bad_off) {
    size_t cap = 0;
    *names = NULL;
    *n = 0;
    for (size_t i = 0; s[i];) {
        char c = s[i];
        if (c == '\'' || c == '"' || c == '`') { /* string / identifier berkutip; kutip ganda = lolos */
            char q = c;
            i++;
            while (s[i]) {
                if (s[i] == q) { if (s[i + 1] == q) { i += 2; continue; } break; }
                i++;
            }
            if (s[i]) i++;
            continue;
        }
        if (c == '[') { while (s[i] && s[i] != ']') i++; if (s[i]) i++; continue; }
        if (c == '-' && s[i + 1] == '-') { while (s[i] && s[i] != '\n') i++; continue; }
        if (c == '/' && s[i + 1] == '*') {
            i += 2;
            while (s[i] && !(s[i] == '*' && s[i + 1] == '/')) i++;
            if (s[i]) i += 2;
            continue;
        }
        if (c == '?' || ((c == '@' || c == '$') && idstart((unsigned char)s[i + 1]))) {
            if (bad_off) *bad_off = i;
            sql_free_params(*names, *n);
            *names = NULL;
            *n = 0;
            return -1;
        }
        if (c == ':' && (i == 0 || s[i - 1] != ':') && idstart((unsigned char)s[i + 1])) {
            size_t j = i + 1;
            while (idchar((unsigned char)s[j])) j++;
            char *nm = morc_xstrndup(s + i + 1, j - i - 1);
            int dup = 0;
            for (size_t k = 0; k < *n; k++) if (!strcmp((*names)[k], nm)) dup = 1;
            if (dup) free(nm);
            else {
                if (*n == cap) { cap = cap ? cap * 2 : 4; *names = morc_xrealloc_array(*names, cap, sizeof **names); }
                (*names)[(*n)++] = nm;
            }
            i = j;
            continue;
        }
        i++;
    }
    return 0;
}

void sql_free_params(char **names, size_t n) {
    for (size_t i = 0; i < n; i++) free(names[i]);
    free(names);
}
