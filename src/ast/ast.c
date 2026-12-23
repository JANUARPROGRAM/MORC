#include "morc/ast.h"
#include "morc/util.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

struct MorcArenaBlock {
    MorcArenaBlock *next;
    size_t used, cap;
    char data[];
};

void *arena_alloc(MorcArena *a, size_t n) {
    if (n > SIZE_MAX / 2) { fputs("morc: alokasi terlalu besar\n", stderr); exit(2); }
    n = (n + 15u) & ~(size_t)15u;
    if (!a->head || a->head->used + n > a->head->cap) {
        size_t cap = n > 16384 ? n : 16384;
        MorcArenaBlock *b = morc_xmalloc(sizeof *b + cap);
        b->next = a->head;
        b->used = 0;
        b->cap = cap;
        a->head = b;
    }
    void *p = a->head->data + a->head->used;
    a->head->used += n;
    memset(p, 0, n);
    return p;
}

char *arena_strdup(MorcArena *a, const char *s) {
    size_t n = strlen(s);
    char *d = arena_alloc(a, n + 1);
    memcpy(d, s, n + 1);
    return d;
}

void arena_free(MorcArena *a) {
    MorcArenaBlock *b = a->head;
    while (b) {
        MorcArenaBlock *nx = b->next;
        free(b);
        b = nx;
    }
    a->head = NULL;
}

static const char *NAMES[] = {
#define X(n) #n,
    MORC_NODE_KINDS(X)
#undef X
};

const char *node_kind_name(NodeKind k) { return k < N__COUNT ? NAMES[k] : "?"; }

void nodevec_push(MorcArena *ar, NodeVec *v, Node *n) {
    if (v->n == v->cap) {
        size_t nc = v->cap ? v->cap * 2 : 4;
        Node **nv = arena_alloc(ar, nc * sizeof *nv);
        if (v->n) memcpy(nv, v->v, v->n * sizeof *nv);
        v->v = nv;
        v->cap = nc;
    }
    v->v[v->n++] = n;
}

static void put_escaped(const char *s, FILE *out) {
    fputc('"', out);
    for (; *s; s++) {
        if (*s == '\n') fputs("\\n", out);
        else if (*s == '"') fputs("\\\"", out);
        else if (*s == '\\') fputs("\\\\", out);
        else fputc(*s, out);
    }
    fputc('"', out);
}

static void dump(const Node *n, int depth, const char *label, FILE *out) {
    if (!n) return;
    for (int i = 0; i < depth; i++) fputs("  ", out);
    if (label) fprintf(out, "%s: ", label);
    fputs(node_kind_name(n->kind), out);
    if (n->text) { fputc(' ', out); put_escaped(n->text, out); }
    if (n->text2) { fputc(' ', out); put_escaped(n->text2, out); }
    static const struct { int f; const char *s; } FL[] = {
        {F_OWNED, "owned"}, {F_CONST, "const"}, {F_MUT, "mut"},
        {F_OPTIONAL, "optional"}, {F_BORROW, "borrow"}, {F_END, "end"}};
    for (size_t i = 0; i < sizeof FL / sizeof FL[0]; i++)
        if (n->flags & FL[i].f) fprintf(out, " [%s]", FL[i].s);
    fprintf(out, " @%d:%d\n", n->line, n->col);
    dump(n->a, depth + 1, NULL, out);
    dump(n->b, depth + 1, NULL, out);
    dump(n->c, depth + 1, NULL, out);
    for (size_t i = 0; i < n->kids.n; i++) dump(n->kids.v[i], depth + 1, NULL, out);
}

void ast_dump(const Node *n, FILE *out) { dump(n, 0, NULL, out); }
