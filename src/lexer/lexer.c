#include "morc/lexer.h"
#include "morc/util.h"
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#define MAX_INDENT 128

typedef struct {
    const char *src;
    size_t len, pos;
    int line;
    size_t line_start;
    MorcDiagList *dl;
    TokenVec *out;
    int flat, base_line, base_col;
    int ind[MAX_INDENT];
    int nind;
    int depth;
} Lx;

typedef struct { char *p; size_t n, cap; } Buf;

static void buf_add(Buf *b, char c) {
    if (b->n + 1 >= b->cap) {
        b->cap = morc_grow_cap(b->cap, b->n + 2, 32);
        b->p = morc_xrealloc(b->p, b->cap);
    }
    b->p[b->n++] = c;
    b->p[b->n] = '\0';
}

static char *buf_take(Buf *b) {
    if (!b->p) return morc_xstrdup("");
    char *r = b->p;
    b->p = NULL;
    b->n = b->cap = 0;
    return r;
}

static int LINE(const Lx *lx) { return lx->flat ? lx->base_line : lx->line; }
static int COL(const Lx *lx, size_t p) {
    return lx->flat ? lx->base_col + (int)p : (int)(p - lx->line_start) + 1;
}

static Token *push(Lx *lx, TokKind k, char *text, int line, int col, int len) {
    TokenVec *tv = lx->out;
    if (tv->n == tv->cap) {
        tv->cap = tv->cap ? tv->cap * 2 : 64;
        tv->v = morc_xrealloc_array(tv->v, tv->cap, sizeof *tv->v);
    }
    Token *t = &tv->v[tv->n++];
    memset(t, 0, sizeof *t);
    t->kind = k;
    t->line = line;
    t->col = col;
    t->len = len;
    t->text = text;
    return t;
}

static void err(Lx *lx, const char *code, int line, int col, int len, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    diag_addv(lx->dl, code, MORC_ERROR, line, col, len, NULL, fmt, ap);
    va_end(ap);
}

static const char *KW_SPELL[] = {
#define X(n, s) s,
    MORC_KEYWORDS(X)
#undef X
};

static const char *RESERVED[] = {"export", "async", "await", "thread", "try"};

const char *tok_kind_name(TokKind k) {
    switch (k) {
    case T_EOF: return "akhir berkas";
    case T_NEWLINE: return "akhir baris";
    case T_INDENT: return "indentasi";
    case T_DEDENT: return "akhir blok";
    case T_IDENT: return "nama";
    case T_INT: return "angka bulat";
    case T_FLOAT: return "angka desimal";
    case T_STRING: return "string";
    case T_SQLTEXT: return "teks SQL";
    case T_RESERVED: return "kata terpesan";
    case T_PLUS: return "'+'";
    case T_MINUS: return "'-'";
    case T_STAR: return "'*'";
    case T_SLASH: return "'/'";
    case T_SLASH2: return "'//'";
    case T_PERCENT: return "'%'";
    case T_LT: return "'<'";
    case T_LE: return "'<='";
    case T_GT: return "'>'";
    case T_GE: return "'>='";
    case T_EQEQ: return "'=='";
    case T_NE: return "'!='";
    case T_ASSIGN: return "'='";
    case T_LPAREN: return "'('";
    case T_RPAREN: return "')'";
    case T_LBRACK: return "'['";
    case T_RBRACK: return "']'";
    case T_LBRACE: return "'{'";
    case T_RBRACE: return "'}'";
    case T_COMMA: return "','";
    case T_COLON: return "':'";
    case T_DOT: return "'.'";
    case T_QQ: return "'?" "?'";
    case T_QUESTION: return "'?'";
    case T_ARROW: return "'->'";
    default:
        if (k > K_FIRST_ && k < K_LAST_) return KW_SPELL[k - K_FIRST_ - 1];
        return "?";
    }
}

void tokens_free(TokenVec *tv) {
    for (size_t i = 0; i < tv->n; i++) {
        Token *t = &tv->v[i];
        free(t->text);
        for (int j = 0; j < t->nparts; j++) free(t->parts[j].text);
        free(t->parts);
    }
    free(tv->v);
    memset(tv, 0, sizeof *tv);
}

static int is_idstart(unsigned char c) { return isalpha(c) || c == '_'; }
static int is_idchar(unsigned char c) { return isalnum(c) || c == '_'; }

static size_t eol_of(const Lx *lx, size_t p) {
    while (p < lx->len && lx->src[p] != '\n') p++;
    return p;
}

/* ---------- string ---------- */

typedef struct { StrPart *v; int n, cap; } Parts;

static void parts_add(Parts *ps, int is_expr, char *text, int line, int col) {
    if (ps->n == ps->cap) {
        ps->cap = ps->cap ? ps->cap * 2 : 4;
        ps->v = morc_xrealloc_array(ps->v, (size_t)ps->cap, sizeof *ps->v);
    }
    ps->v[ps->n].is_expr = is_expr;
    ps->v[ps->n].text = text;
    ps->v[ps->n].line = line;
    ps->v[ps->n].col = col;
    ps->n++;
}

static void lex_string(Lx *lx) {
    const char *s = lx->src;
    size_t start = lx->pos, p = start + 1;
    int sline = LINE(lx), scol = COL(lx, start);
    Buf lit = {0};
    Parts ps = {0};
    int ok = 1;

    for (;;) {
        if (p >= lx->len || s[p] == '\n' || (s[p] == '\r' && p + 1 < lx->len && s[p + 1] == '\n')) {
            err(lx, "MORC-L002", sline, scol, 1, "string tidak ditutup");
            ok = 0;
            break;
        }
        char c = s[p];
        if (c == '"') { p++; break; }
        if (c == '\\') {
            char n = p + 1 < lx->len ? s[p + 1] : '\0';
            switch (n) {
            case 'n': buf_add(&lit, '\n'); break;
            case 't': buf_add(&lit, '\t'); break;
            case '\\': buf_add(&lit, '\\'); break;
            case '"': buf_add(&lit, '"'); break;
            case '{': buf_add(&lit, '{'); break;
            case '}': buf_add(&lit, '}'); break;
            default:
                err(lx, "MORC-L005", LINE(lx), COL(lx, p), 2, "escape '\\%c' tidak valid", n && n != '\n' ? n : ' ');
            }
            p += (n && n != '\n') ? 2 : 1;
            continue;
        }
        if (c == '{') {
            size_t es = p + 1, q = es;
            int d = 1, bad = 0;
            while (q < lx->len && s[q] != '\n') {
                if (s[q] == '{') d++;
                else if (s[q] == '}') { if (--d == 0) break; }
                else if (s[q] == '"') { bad = 1; break; }
                q++;
            }
            if (bad) {
                err(lx, "MORC-L006", LINE(lx), COL(lx, p), 1,
                    "string bersarang di dalam interpolasi belum didukung pada M0");
                ok = 0;
                break;
            }
            if (d != 0) {
                err(lx, "MORC-L006", LINE(lx), COL(lx, p), 1, "interpolasi '{' tidak ditutup");
                ok = 0;
                break;
            }
            int blank = 1;
            for (size_t k = es; k < q; k++)
                if (s[k] != ' ' && s[k] != '\t') { blank = 0; break; }
            if (blank) {
                err(lx, "MORC-L006", LINE(lx), COL(lx, p), q - p + 1 > 0 ? (int)(q - p + 1) : 1,
                    "interpolasi kosong");
                p = q + 1;
                continue;
            }
            if (lit.n) parts_add(&ps, 0, buf_take(&lit), sline, scol);
            parts_add(&ps, 1, morc_xstrndup(s + es, q - es), LINE(lx), COL(lx, es));
            p = q + 1;
            continue;
        }
        if (c == '}') {
            err(lx, "MORC-L006", LINE(lx), COL(lx, p), 1, "'}' tanpa pasangan di dalam string");
            p++;
            continue;
        }
        buf_add(&lit, c);
        p++;
    }

    if (!ok) {
        free(lit.p);
        for (int i = 0; i < ps.n; i++) free(ps.v[i].text);
        free(ps.v);
        lx->pos = eol_of(lx, p);
        return;
    }
    if (lit.n || ps.n == 0) parts_add(&ps, 0, buf_take(&lit), sline, scol);
    else free(lit.p);
    Token *t = push(lx, T_STRING, NULL, sline, scol, (int)(p - start));
    t->parts = ps.v;
    t->nparts = ps.n;
    lx->pos = p;
}

/* ---------- token tunggal ---------- */

static void lex_number(Lx *lx) {
    const char *s = lx->src;
    size_t start = lx->pos, p = start;
    int is_float = 0;
    if (s[p] == '0' && p + 1 < lx->len && (s[p + 1] == 'x' || s[p + 1] == 'X')) {
        p += 2;
        size_t d0 = p;
        while (p < lx->len && (isxdigit((unsigned char)s[p]) || s[p] == '_')) p++;
        if (p == d0) {
            err(lx, "MORC-L003", LINE(lx), COL(lx, start), 2, "literal heksadesimal tidak memiliki digit");
        }
    } else {
        while (p < lx->len && (isdigit((unsigned char)s[p]) || s[p] == '_')) p++;
        if (p + 1 < lx->len && s[p] == '.' && isdigit((unsigned char)s[p + 1])) {
            is_float = 1;
            p++;
            while (p < lx->len && (isdigit((unsigned char)s[p]) || s[p] == '_')) p++;
        }
        if (p < lx->len && (s[p] == 'e' || s[p] == 'E')) {
            size_t q = p + 1;
            if (q < lx->len && (s[q] == '+' || s[q] == '-')) q++;
            if (q < lx->len && isdigit((unsigned char)s[q])) {
                is_float = 1;
                p = q;
                while (p < lx->len && isdigit((unsigned char)s[p])) p++;
            }
        }
    }
    if (p < lx->len && is_idchar((unsigned char)s[p])) {
        err(lx, "MORC-L003", LINE(lx), COL(lx, start), (int)(p - start) + 1, "literal angka tidak valid");
        while (p < lx->len && is_idchar((unsigned char)s[p])) p++;
    }
    push(lx, is_float ? T_FLOAT : T_INT, morc_xstrndup(s + start, p - start), LINE(lx), COL(lx, start),
         (int)(p - start));
    lx->pos = p;
}

static void lex_word(Lx *lx) {
    const char *s = lx->src;
    size_t start = lx->pos, p = start;
    while (p < lx->len && is_idchar((unsigned char)s[p])) p++;
    size_t n = p - start;
    char *w = morc_xstrndup(s + start, n);
    TokKind k = T_IDENT;
    for (size_t i = 0; i < sizeof KW_SPELL / sizeof KW_SPELL[0]; i++)
        if (strcmp(KW_SPELL[i], w) == 0) { k = (TokKind)(K_FIRST_ + 1 + (int)i); break; }
    if (k == T_IDENT)
        for (size_t i = 0; i < sizeof RESERVED / sizeof RESERVED[0]; i++)
            if (strcmp(RESERVED[i], w) == 0) { k = T_RESERVED; break; }
    push(lx, k, w, LINE(lx), COL(lx, start), (int)n);
    lx->pos = p;
}

static void lex_one(Lx *lx) {
    const char *s = lx->src;
    size_t p = lx->pos;
    unsigned char c = (unsigned char)s[p];
    char n = p + 1 < lx->len ? s[p + 1] : '\0';
    int line = LINE(lx), col = COL(lx, p);

    if (c == '"') { lex_string(lx); return; }
    if (isdigit(c)) { lex_number(lx); return; }
    if (is_idstart(c)) { lex_word(lx); return; }

    TokKind k = T_EOF;
    int w = 1;
    switch (c) {
    case '+': k = T_PLUS; break;
    case '*': k = T_STAR; break;
    case '%': k = T_PERCENT; break;
    case ',': k = T_COMMA; break;
    case ':': k = T_COLON; break;
    case '.': k = T_DOT; break;
    case '-': if (n == '>') { k = T_ARROW; w = 2; } else k = T_MINUS; break;
    case '/': if (n == '/') { k = T_SLASH2; w = 2; } else k = T_SLASH; break;
    case '<': if (n == '=') { k = T_LE; w = 2; } else k = T_LT; break;
    case '>': if (n == '=') { k = T_GE; w = 2; } else k = T_GT; break;
    case '=': if (n == '=') { k = T_EQEQ; w = 2; } else k = T_ASSIGN; break;
    case '!': if (n == '=') { k = T_NE; w = 2; } break;
    case '?': if (n == '?') { k = T_QQ; w = 2; } else k = T_QUESTION; break;
    case '(': k = T_LPAREN; lx->depth++; break;
    case '[': k = T_LBRACK; lx->depth++; break;
    case '{': k = T_LBRACE; lx->depth++; break;
    case ')': k = T_RPAREN; if (lx->depth > 0) lx->depth--; break;
    case ']': k = T_RBRACK; if (lx->depth > 0) lx->depth--; break;
    case '}': k = T_RBRACE; if (lx->depth > 0) lx->depth--; break;
    default: break;
    }
    if (k == T_EOF) {
        if (c >= 0x80)
            err(lx, "MORC-L003", line, col, 1, "karakter non-ASCII di luar string/komentar (identifier hanya ASCII pada M0)");
        else
            err(lx, "MORC-L003", line, col, 1, "karakter '%c' tidak dikenal", (char)c);
        lx->pos = p + 1;
        return;
    }
    push(lx, k, morc_xstrndup(s + p, (size_t)w), line, col, w);
    lx->pos = p + (size_t)w;
}

static void lex_line_tokens(Lx *lx) {
    while (lx->pos < lx->len) {
        char c = lx->src[lx->pos];
        if (c == '\n') break;
        if (c == ' ' || c == '\t' || c == '\r') { lx->pos++; continue; }
        if (c == '#') { lx->pos = eol_of(lx, lx->pos); break; }
        lex_one(lx);
    }
}

/* ---------- layout ---------- */

static void handle_indent(Lx *lx, int spaces, int col) {
    int cur = lx->ind[lx->nind - 1];
    if (spaces % 4 != 0) {
        err(lx, "MORC-L004", lx->line, 1, col > 1 ? col - 1 : 1,
            "indentasi %d spasi bukan kelipatan 4", spaces);
        spaces = (spaces / 4) * 4;
    }
    if (spaces > cur) {
        if (spaces - cur > 4)
            err(lx, "MORC-L004", lx->line, 1, col > 1 ? col - 1 : 1,
                "indentasi naik lebih dari satu level (dari %d ke %d spasi)", cur, spaces);
        if (lx->nind >= MAX_INDENT) {
            err(lx, "MORC-L004", lx->line, 1, 1, "blok bersarang terlalu dalam");
            return;
        }
        lx->ind[lx->nind++] = spaces;
        push(lx, T_INDENT, NULL, lx->line, 1, col > 1 ? col - 1 : 1);
    } else if (spaces < cur) {
        while (lx->nind > 1 && lx->ind[lx->nind - 1] > spaces) {
            lx->nind--;
            push(lx, T_DEDENT, NULL, lx->line, 1, 1);
        }
        if (lx->ind[lx->nind - 1] != spaces)
            err(lx, "MORC-L004", lx->line, 1, col > 1 ? col - 1 : 1,
                "indentasi %d spasi tidak cocok dengan level blok mana pun", spaces);
    }
}

static void lex_sql_block(Lx *lx) {
    const char *s = lx->src;
    int need = lx->ind[lx->nind - 1] + 4;
    size_t p = lx->pos;
    int ln = lx->line, first_line = 0, pending_blank = 0;
    size_t end_pos = lx->pos;
    int end_line = lx->line;
    Buf text = {0};

    while (p < lx->len) {
        size_t ls = p;
        int spaces = 0, tab_reported = 0;
        while (p < lx->len && (s[p] == ' ' || s[p] == '\t')) {
            if (s[p] == '\t' && !tab_reported) {
                err(lx, "MORC-L001", ln, (int)(p - ls) + 1, 1, "tab tidak diperbolehkan untuk indentasi");
                tab_reported = 1;
            }
            spaces += s[p] == '\t' ? 4 : 1;
            p++;
        }
        size_t le = p;
        while (le < lx->len && s[le] != '\n') le++;
        int blank = (p >= lx->len || s[p] == '\n' || (s[p] == '\r' && (p + 1 >= lx->len || s[p + 1] == '\n')));
        if (blank) {
            if (first_line) pending_blank++;
            p = le < lx->len ? le + 1 : le;
            ln++;
            continue;
        }
        if (spaces < need) { p = ls; break; }
        if (!first_line) first_line = ln;
        else buf_add(&text, '\n');
        for (; pending_blank > 0; pending_blank--) buf_add(&text, '\n');
        size_t cs = ls;
        int skipped = 0;
        while (cs < le && skipped < need && (s[cs] == ' ' || s[cs] == '\t')) { skipped += s[cs] == '\t' ? 4 : 1; cs++; }
        size_t ce = le;
        if (ce > cs && s[ce - 1] == '\r') ce--;
        for (size_t k = cs; k < ce; k++) buf_add(&text, s[k]);
        p = le < lx->len ? le + 1 : le;
        ln++;
        end_pos = p;
        end_line = ln;
    }
    if (!first_line) { free(text.p); return; }
    push(lx, T_INDENT, NULL, first_line, 1, need);
    push(lx, T_SQLTEXT, buf_take(&text), first_line, need + 1, 1);
    push(lx, T_DEDENT, NULL, end_line, 1, 1);
    push(lx, T_NEWLINE, NULL, end_line, 1, 0); /* NEWLINE implisit penutup pernyataan */
    lx->pos = end_pos;
    lx->line = end_line;
    lx->line_start = end_pos;
}

void lex_source(const char *src, size_t len, MorcDiagList *dl, TokenVec *out) {
    Lx lx;
    memset(&lx, 0, sizeof lx);
    lx.src = src;
    lx.len = len;
    lx.line = 1;
    lx.dl = dl;
    lx.out = out;
    lx.nind = 1;

    while (lx.pos < lx.len) {
        lx.line_start = lx.pos;
        if (lx.depth == 0) {
            size_t p = lx.pos;
            int spaces = 0, tab_reported = 0;
            while (p < lx.len && (src[p] == ' ' || src[p] == '\t')) {
                if (src[p] == '\t' && !tab_reported) {
                    err(&lx, "MORC-L001", lx.line, (int)(p - lx.line_start) + 1, 1,
                        "tab tidak diperbolehkan untuk indentasi");
                    tab_reported = 1;
                }
                spaces += src[p] == '\t' ? 4 : 1;
                p++;
            }
            if (p >= lx.len || src[p] == '\n' || src[p] == '#' || (src[p] == '\r' && (p + 1 >= lx.len || src[p + 1] == '\n'))) {
                lx.pos = eol_of(&lx, p);
                if (lx.pos < lx.len) lx.pos++;
                lx.line++;
                continue;
            }
            handle_indent(&lx, spaces, (int)(p - lx.line_start) + 1);
            lx.pos = p;
        }
        size_t before = out->n;
        lex_line_tokens(&lx);
        int pending_sql = 0;
        if (lx.depth == 0 && out->n > before) {
            size_t n = out->n;
            if (n >= 3 && out->v[n - 1].kind == T_COLON && out->v[n - 2].kind == T_IDENT && out->v[n - 3].kind == K_SQL)
                pending_sql = 1;
            push(&lx, T_NEWLINE, NULL, lx.line, (int)(lx.pos - lx.line_start) + 1, 0);
        }
        if (lx.pos < lx.len) lx.pos++; /* '\n' */
        lx.line++;
        lx.line_start = lx.pos;
        if (pending_sql) lex_sql_block(&lx);
    }
    if (out->n > 0) {
        TokKind lk = out->v[out->n - 1].kind;
        if (lk != T_NEWLINE && lk != T_DEDENT) push(&lx, T_NEWLINE, NULL, lx.line, 1, 0);
    }
    while (lx.nind > 1) {
        lx.nind--;
        push(&lx, T_DEDENT, NULL, lx.line, 1, 1);
    }
    push(&lx, T_EOF, NULL, lx.line, 1, 0);
}

void lex_fragment(const char *src, size_t len, int line, int col, MorcDiagList *dl, TokenVec *out) {
    Lx lx;
    memset(&lx, 0, sizeof lx);
    lx.src = src;
    lx.len = len;
    lx.dl = dl;
    lx.out = out;
    lx.flat = 1;
    lx.base_line = line;
    lx.base_col = col;
    lx.nind = 1;
    lex_line_tokens(&lx);
    push(&lx, T_EOF, NULL, line, col + (int)len, 0);
}
