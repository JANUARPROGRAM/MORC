#ifndef MORC_AST_H
#define MORC_AST_H
#include <stddef.h>
#include <stdio.h>

typedef struct MorcArenaBlock MorcArenaBlock;
typedef struct { MorcArenaBlock *head; } MorcArena;

void *arena_alloc(MorcArena *a, size_t n);
char *arena_strdup(MorcArena *a, const char *s);
void arena_free(MorcArena *a);

#define MORC_NODE_KINDS(X) \
    X(PROGRAM) X(SECURITY) X(ALLOW) X(DENY) X(FUNC) X(PARAM) X(STRUCT) X(FIELD) X(ENUM) \
    X(VARIANT) X(TRAIT) X(FUNCSIG) X(IMPL) X(DATABASE) X(STATE) X(COMPUTED) X(APP) \
    X(WINDOW) X(UIASSIGN) X(WIDGET) X(BLOCK) X(SHOW) X(ASSIGN) X(GIVE) X(REQUIRE) X(ENSURE) \
    X(STOP) X(SKIP) X(RUN) X(EXPRSTMT) X(IF) X(REPEAT) X(WHILE) X(FOR) X(MATCH) X(CASE) \
    X(UNSAFE) X(PATTERN) X(TYPE) X(INT) X(FLOAT) X(STR) X(STRLIT) X(INTERP) X(BOOL) X(NULLLIT) \
    X(IDENT) X(BINARY) X(UNARY) X(MOVE) X(BORROW) X(CALL) X(ARG) X(MEMBER) \
    X(INDEX) X(TUPLE) X(ARRAY) X(RECORD) X(MAP) X(PAIR) X(EMPTYBRACE) X(SQL) X(IMPORT) X(TRANSACTION)

typedef enum {
#define X(n) N_##n,
    MORC_NODE_KINDS(X)
#undef X
    N__COUNT
} NodeKind;

enum {
    F_OWNED = 1, F_CONST = 2, F_MUT = 4, F_OPTIONAL = 8, F_BORROW = 16, F_END = 32, F_UI = 64
};

typedef struct Node Node;
typedef struct { Node **v; size_t n, cap; } NodeVec;

struct Node {
    NodeKind kind;
    int line, col;
    int file; /* indeks berkas sumber (untuk diagnostik) */
    const char *text;
    const char *text2;
    Node *a, *b, *c;
    NodeVec kids;
    int flags;
};

const char *node_kind_name(NodeKind k);
void nodevec_push(MorcArena *ar, NodeVec *v, Node *n);
void ast_dump(const Node *n, FILE *out);

#endif
