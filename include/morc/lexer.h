#ifndef MORC_LEXER_H
#define MORC_LEXER_H
#include "morc/diag.h"
#include <stddef.h>

#define MORC_KEYWORDS(X) \
    X(SHOW, "show") X(MAKE, "make") X(GIVE, "give") X(IF, "if") X(OTHERWISE, "otherwise") \
    X(REPEAT, "repeat") X(WHILE, "while") X(FOR, "for") X(IN, "in") X(STOP, "stop") \
    X(SKIP, "skip") X(END, "end") X(REQUIRE, "require") X(ENSURE, "ensure") X(STATE, "state") \
    X(COMPUTED, "computed") X(CONST, "const") X(STRUCT, "struct") X(ENUM, "enum") \
    X(TRAIT, "trait") X(IMPL, "impl") X(MATCH, "match") X(CASE, "case") X(TRUE, "true") \
    X(FALSE, "false") X(NULL, "null") X(AND, "and") X(OR, "or") X(NOT, "not") \
    X(DATABASE, "database") X(CONNECT, "connect") X(SQL, "sql") \
    X(WINDOW, "window") X(RUN, "run") X(ALLOW, "allow") X(DENY, "deny") \
    X(SECURITY, "security") X(UNSAFE, "unsafe") X(MOVE, "move") X(BORROW, "borrow") \
    X(MUT, "mut") X(OWNED, "owned") X(IMPORT, "import")

typedef enum {
    T_EOF, T_NEWLINE, T_INDENT, T_DEDENT, T_IDENT, T_INT, T_FLOAT, T_STRING, T_SQLTEXT,
    T_RESERVED,
    T_PLUS, T_MINUS, T_STAR, T_SLASH, T_SLASH2, T_PERCENT, T_LT, T_LE, T_GT, T_GE,
    T_EQEQ, T_NE, T_ASSIGN, T_LPAREN, T_RPAREN, T_LBRACK, T_RBRACK, T_LBRACE, T_RBRACE,
    T_COMMA, T_COLON, T_DOT, T_QQ, T_QUESTION, T_ARROW,
    K_FIRST_,
#define X(n, s) K_##n,
    MORC_KEYWORDS(X)
#undef X
    K_LAST_
} TokKind;

typedef struct {
    int is_expr;   /* 1 = ekspresi interpolasi, 0 = teks literal */
    char *text;
    int line, col; /* posisi awal teks (untuk ekspresi: karakter setelah '{') */
} StrPart;

typedef struct {
    TokKind kind;
    int line, col, len;
    char *text;      /* lexeme / nilai; untuk SQLTEXT: isi SQL */
    StrPart *parts;  /* hanya T_STRING */
    int nparts;
} Token;

typedef struct {
    Token *v;
    size_t n, cap;
} TokenVec;

/* Lexing penuh dengan aturan layout (NEWLINE/INDENT/DEDENT, blok SQL mentah). */
void lex_source(const char *src, size_t len, MorcDiagList *dl, TokenVec *out);
/* Lexing satu baris tanpa layout, untuk ekspresi interpolasi string. */
void lex_fragment(const char *src, size_t len, int line, int col, MorcDiagList *dl, TokenVec *out);

const char *tok_kind_name(TokKind k);
void tokens_free(TokenVec *tv);

#endif
