#include "morc/parser.h"
#include "morc/sqlscan.h"
#include "morc/util.h"
#include <setjmp.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    const TokenVec *tv;
    size_t i;
    MorcDiagList *dl;
    MorcArena *ar;
    int file;
    jmp_buf jb;
} P;

static Node *parse_expr(P *p);
static Node *parse_statement(P *p);
static Node *parse_block(P *p, const Token *hdr);
static Node *parse_type(P *p);
static Node *parse_primary(P *p);

/* ---------- util token ---------- */

static const Token *cur(const P *p) { return &p->tv->v[p->i]; }
static const Token *peekk(const P *p, size_t k) {
    size_t j = p->i + k;
    if (j >= p->tv->n) j = p->tv->n - 1;
    return &p->tv->v[j];
}
static int at(const P *p, TokKind k) { return cur(p)->kind == k; }
static const Token *adv(P *p) {
    const Token *t = cur(p);
    if (t->kind != T_EOF) p->i++;
    return t;
}
static int accept(P *p, TokKind k) {
    if (at(p, k)) { adv(p); return 1; }
    return 0;
}

static const char *desc(const Token *t, char *buf, size_t n) {
    switch (t->kind) {
    case T_IDENT: snprintf(buf, n, "nama '%s'", t->text); break;
    case T_INT: case T_FLOAT: snprintf(buf, n, "angka '%s'", t->text); break;
    case T_RESERVED: snprintf(buf, n, "kata terpesan '%s'", t->text); break;
    case T_EOF: case T_NEWLINE: case T_INDENT: case T_DEDENT: case T_STRING: case T_SQLTEXT:
        snprintf(buf, n, "%s", tok_kind_name(t->kind)); break;
    default:
        if (t->kind > K_FIRST_ && t->kind < K_LAST_) snprintf(buf, n, "'%s'", tok_kind_name(t->kind));
        else snprintf(buf, n, "%s", tok_kind_name(t->kind));
    }
    return buf;
}

static _Noreturn void failv(P *p, int line, int col, int len, const char *code, const char *help,
                            const char *fmt, va_list ap) {
    diag_addv(p->dl, code, MORC_ERROR, line, col, len, help, fmt, ap);
    longjmp(p->jb, 1);
}

static _Noreturn void fail_at(P *p, const Token *t, const char *code, const char *help, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    failv(p, t->line, t->col, t->len, code, help, fmt, ap);
}

static const Token *expect(P *p, TokKind k, const char *what) {
    if (!at(p, k)) {
        char b[96];
        fail_at(p, cur(p), "MORC-P001", NULL, "diharapkan %s, ditemukan %s", what ? what : tok_kind_name(k),
                desc(cur(p), b, sizeof b));
    }
    return adv(p);
}

static void end_stmt(P *p) {
    if (at(p, T_NEWLINE)) { adv(p); return; }
    if (at(p, T_EOF)) return;
    char b[96];
    fail_at(p, cur(p), "MORC-P001", NULL, "diharapkan akhir baris, ditemukan %s", desc(cur(p), b, sizeof b));
}

static Node *mk(P *p, NodeKind k, const Token *t) {
    Node *n = arena_alloc(p->ar, sizeof *n);
    n->kind = k;
    n->line = t->line;
    n->col = t->col;
    n->file = p->file;
    return n;
}
static const char *S(P *p, const char *s) { return arena_strdup(p->ar, s); }
static void push(P *p, Node *parent, Node *child) { nodevec_push(p->ar, &parent->kids, child); }

/* ---------- blok ---------- */

static void begin_body(P *p, const Token *hdr) {
    if (!at(p, T_NEWLINE))
        fail_at(p, cur(p), "MORC-P002", NULL,
                "isi blok harus berada di baris berikutnya (blok satu baris belum didukung pada M0)");
    adv(p);
    if (!at(p, T_INDENT))
        fail_at(p, hdr, "MORC-P002", NULL, "blok kosong: tidak ada isi ber-indentasi setelah '%s'",
                hdr->text ? hdr->text : tok_kind_name(hdr->kind));
    adv(p);
}

static void end_body(P *p) {
    if (!at(p, T_DEDENT)) {
        char b[96];
        fail_at(p, cur(p), "MORC-P001", NULL, "diharapkan akhir blok, ditemukan %s", desc(cur(p), b, sizeof b));
    }
    adv(p);
}

static Node *parse_block(P *p, const Token *hdr) {
    begin_body(p, hdr);
    Node *b = mk(p, N_BLOCK, &p->tv->v[p->i - 1]);
    while (!at(p, T_DEDENT) && !at(p, T_EOF)) push(p, b, parse_statement(p));
    end_body(p);
    return b;
}

/* 'end' opsional: menutup seluruh pernyataan majemuk; kolom harus sama dengan header. */
static void maybe_end(P *p, const Token *hdr, Node *n) {
    if (!at(p, K_END)) return;
    const Token *e = cur(p);
    if (e->col != hdr->col)
        fail_at(p, e, "MORC-P003", NULL, "'end' berada di kolom %d, sedangkan header pernyataan di kolom %d",
                e->col, hdr->col);
    adv(p);
    n->flags |= F_END;
    end_stmt(p);
}

/* ---------- tipe ---------- */

static Node *parse_type_base(P *p) {
    const Token *t = cur(p);
    if (t->kind == K_BORROW) {
        adv(p);
        Node *n = mk(p, N_TYPE, t);
        n->text = S(p, "borrow");
        n->flags |= F_BORROW;
        if (accept(p, K_MUT)) n->flags |= F_MUT;
        n->a = parse_type_base(p);
        return n;
    }
    if (t->kind == T_LPAREN) {
        adv(p);
        Node *n = mk(p, N_TYPE, t);
        n->text = S(p, "Tuple");
        push(p, n, parse_type(p));
        expect(p, T_COMMA, "','");
        push(p, n, parse_type(p));
        while (accept(p, T_COMMA)) push(p, n, parse_type(p));
        expect(p, T_RPAREN, "')'");
        return n;
    }
    const Token *id = expect(p, T_IDENT, "nama tipe");
    Node *n = mk(p, N_TYPE, id);
    n->text = S(p, id->text);
    if (at(p, T_DOT) && peekk(p, 1)->kind == T_IDENT) { /* tipe berkualifikasi modul: alias.Nama */
        adv(p);
        const Token *nm = adv(p);
        size_t la = strlen(id->text), lb = strlen(nm->text);
        char *q = arena_alloc(p->ar, la + lb + 2);
        memcpy(q, id->text, la);
        q[la] = '.';
        memcpy(q + la + 1, nm->text, lb + 1);
        n->text = q;
    }
    if (accept(p, T_LT)) {
        push(p, n, parse_type(p));
        while (accept(p, T_COMMA)) push(p, n, parse_type(p));
        expect(p, T_GT, "'>'");
    }
    return n;
}

static Node *parse_type(P *p) {
    Node *n = parse_type_base(p);
    if (accept(p, T_QUESTION)) n->flags |= F_OPTIONAL;
    return n;
}

/* ---------- ekspresi ---------- */

static Node *parse_interp(P *p, const StrPart *sp) {
    TokenVec tv;
    memset(&tv, 0, sizeof tv);
    int before = diag_error_count(p->dl);
    lex_fragment(sp->text, strlen(sp->text), sp->line, sp->col, p->dl, &tv);
    if (diag_error_count(p->dl) > before) {
        tokens_free(&tv);
        longjmp(p->jb, 1);
    }
    P q;
    memset(&q, 0, sizeof q);
    q.tv = &tv;
    q.dl = p->dl;
    q.ar = p->ar;
    q.file = p->file;
    if (setjmp(q.jb)) {
        tokens_free(&tv);
        longjmp(p->jb, 1);
    }
    Node *e = parse_expr(&q);
    if (!at(&q, T_EOF)) {
        char b[96];
        fail_at(&q, cur(&q), "MORC-P001", NULL, "token tidak terduga di dalam interpolasi: %s", desc(cur(&q), b, sizeof b));
    }
    tokens_free(&tv);
    return e;
}

static Node *parse_string(P *p, const Token *t) {
    Node *n = mk(p, N_STR, t);
    int has_expr = 0;
    for (int i = 0; i < t->nparts; i++)
        if (t->parts[i].is_expr) has_expr = 1;
    if (!has_expr) {
        n->text = S(p, t->parts[0].text);
        return n;
    }
    for (int i = 0; i < t->nparts; i++) {
        const StrPart *sp = &t->parts[i];
        if (!sp->is_expr) {
            Node *l = mk(p, N_STRLIT, t);
            l->text = S(p, sp->text);
            push(p, n, l);
        } else {
            Node *in = mk(p, N_INTERP, t);
            in->line = sp->line;
            in->col = sp->col;
            in->a = parse_interp(p, sp);
            push(p, n, in);
        }
    }
    return n;
}

static Node *parse_args_into(P *p, Node *call) {
    if (!at(p, T_RPAREN)) {
        do {
            const Token *t = cur(p);
            Node *arg = mk(p, N_ARG, t);
            if (t->kind == T_IDENT && peekk(p, 1)->kind == T_COLON) {
                arg->text = S(p, t->text);
                adv(p);
                adv(p);
            }
            arg->a = parse_expr(p);
            push(p, call, arg);
        } while (accept(p, T_COMMA));
    }
    expect(p, T_RPAREN, "')'");
    return call;
}

static Node *parse_primary(P *p) {
    const Token *t = cur(p);
    Node *n;
    switch (t->kind) {
    case T_INT: adv(p); n = mk(p, N_INT, t); n->text = S(p, t->text); return n;
    case T_FLOAT: adv(p); n = mk(p, N_FLOAT, t); n->text = S(p, t->text); return n;
    case T_STRING: adv(p); return parse_string(p, t);
    case K_TRUE: case K_FALSE: adv(p); n = mk(p, N_BOOL, t); n->text = S(p, t->text); return n;
    case K_NULL: adv(p); return mk(p, N_NULLLIT, t);
    case T_IDENT: adv(p); n = mk(p, N_IDENT, t); n->text = S(p, t->text); return n;
    case T_LPAREN: {
        adv(p);
        Node *e = parse_expr(p);
        if (at(p, T_COMMA)) {
            n = mk(p, N_TUPLE, t);
            push(p, n, e);
            while (accept(p, T_COMMA)) push(p, n, parse_expr(p));
            expect(p, T_RPAREN, "')'");
            return n;
        }
        expect(p, T_RPAREN, "')'");
        return e;
    }
    case T_LBRACK: {
        adv(p);
        n = mk(p, N_ARRAY, t);
        if (!at(p, T_RBRACK)) {
            do push(p, n, parse_expr(p)); while (accept(p, T_COMMA));
        }
        expect(p, T_RBRACK, "']'");
        return n;
    }
    case T_LBRACE: {
        adv(p);
        if (accept(p, T_RBRACE)) return mk(p, N_EMPTYBRACE, t);
        int record = at(p, T_IDENT) && peekk(p, 1)->kind == T_COLON;
        n = mk(p, record ? N_RECORD : N_MAP, t);
        do {
            const Token *k = cur(p);
            Node *pair = mk(p, N_PAIR, k);
            if (record) {
                if (!(k->kind == T_IDENT && peekk(p, 1)->kind == T_COLON))
                    fail_at(p, k, "MORC-P001", "record memakai key berupa nama (nama: nilai); Map memakai key ekspresi lain. Keduanya tidak boleh dicampur",
                            "entri record harus berbentuk 'nama: nilai'");
                pair->text = S(p, k->text);
                adv(p);
                adv(p);
            } else {
                if (k->kind == T_IDENT && peekk(p, 1)->kind == T_COLON)
                    fail_at(p, k, "MORC-P001", "record memakai key berupa nama (nama: nilai); Map memakai key ekspresi lain. Keduanya tidak boleh dicampur",
                            "entri Map tidak boleh berupa 'nama: nilai' (itu sintaks record)");
                pair->a = parse_expr(p);
                expect(p, T_COLON, "':'");
            }
            if (record) pair->a = parse_expr(p);
            else pair->b = parse_expr(p);
            push(p, n, pair);
        } while (accept(p, T_COMMA));
        expect(p, T_RBRACE, "'}'");
        return n;
    }
    case K_SQL: {
        adv(p);
        const Token *db = expect(p, T_IDENT, "nama database");
        expect(p, T_COLON, "':'");
        if (!at(p, T_NEWLINE))
            fail_at(p, cur(p), "MORC-P002", NULL, "blok SQL harus dimulai di baris berikutnya");
        adv(p);
        if (!at(p, T_INDENT)) fail_at(p, t, "MORC-P002", NULL, "blok SQL kosong setelah 'sql %s:'", db->text);
        adv(p);
        const Token *tx = expect(p, T_SQLTEXT, "teks SQL");
        expect(p, T_DEDENT, "akhir blok");
        n = mk(p, N_SQL, t);
        n->text = S(p, db->text);
        n->text2 = S(p, tx->text);
        char **pn = NULL;
        size_t npn = 0, bad = 0;
        if (sql_scan_params(tx->text, &pn, &npn, &bad) != 0)
            fail_at(p, t, "MORC-D002", "gaya parameter SQL selain :nama (?, @x, $x) tidak didukung; ikat nilai dengan :nama dari variabel",
                    "parameter SQL harus bernama (:nama)");
        for (size_t i = 0; i < npn; i++) { /* tiap parameter menjadi simpul IDENT: diselesaikan seperti variabel biasa */
            Node *id = mk(p, N_IDENT, t);
            id->text = S(p, pn[i]);
            id->text2 = id->text;
            push(p, n, id);
        }
        sql_free_params(pn, npn);
        return n;
    }
    case T_RESERVED:
        fail_at(p, t, "MORC-P001", "kata ini dicadangkan untuk fitur masa depan dan belum bisa dipakai sebagai nama",
                "kata '%s' dicadangkan", t->text);
    default: {
        char b[96];
        fail_at(p, t, "MORC-P001", NULL, "diharapkan ekspresi, ditemukan %s", desc(t, b, sizeof b));
    }
    }
}

static Node *parse_postfix(P *p) {
    Node *e = parse_primary(p);
    for (;;) {
        const Token *t = cur(p);
        if (t->kind == T_DOT) {
            adv(p);
            const Token *id = expect(p, T_IDENT, "nama anggota");
            Node *m = mk(p, N_MEMBER, t);
            m->text = S(p, id->text);
            m->a = e;
            e = m;
        } else if (t->kind == T_LBRACK) {
            adv(p);
            Node *ix = mk(p, N_INDEX, t);
            ix->a = e;
            ix->b = parse_expr(p);
            expect(p, T_RBRACK, "']'");
            e = ix;
        } else if (t->kind == T_LPAREN) {
            adv(p);
            Node *c = mk(p, N_CALL, t);
            c->a = e;
            parse_args_into(p, c);
            e = c;
        } else {
            return e;
        }
    }
}

static Node *parse_unary(P *p) {
    const Token *t = cur(p);
    if (t->kind == T_MINUS) {
        adv(p);
        Node *n = mk(p, N_UNARY, t);
        n->text = S(p, "-");
        n->a = parse_unary(p);
        return n;
    }
    if (t->kind == K_MOVE) {
        adv(p);
        Node *n = mk(p, N_MOVE, t);
        n->a = parse_unary(p);
        return n;
    }
    if (t->kind == K_BORROW) {
        adv(p);
        Node *n = mk(p, N_BORROW, t);
        if (accept(p, K_MUT)) n->flags |= F_MUT;
        n->a = parse_unary(p);
        return n;
    }
    return parse_postfix(p);
}

static Node *binary(P *p, const Token *op, Node *l, Node *r) {
    Node *n = mk(p, N_BINARY, op);
    n->text = S(p, op->text);
    n->a = l;
    n->b = r;
    return n;
}

static Node *parse_mul(P *p) {
    Node *l = parse_unary(p);
    while (at(p, T_STAR) || at(p, T_SLASH) || at(p, T_SLASH2) || at(p, T_PERCENT)) {
        const Token *op = adv(p);
        l = binary(p, op, l, parse_unary(p));
    }
    return l;
}

static Node *parse_add(P *p) {
    Node *l = parse_mul(p);
    while (at(p, T_PLUS) || at(p, T_MINUS)) {
        const Token *op = adv(p);
        l = binary(p, op, l, parse_mul(p));
    }
    return l;
}

static int is_cmp(TokKind k) {
    return k == T_LT || k == T_LE || k == T_GT || k == T_GE || k == T_EQEQ || k == T_NE;
}

static Node *parse_cmp(P *p) {
    Node *l = parse_add(p);
    if (is_cmp(cur(p)->kind)) {
        const Token *op = adv(p);
        l = binary(p, op, l, parse_add(p));
        if (is_cmp(cur(p)->kind))
            fail_at(p, cur(p), "MORC-P001", "gunakan 'and' untuk menggabungkan dua perbandingan",
                    "perbandingan berantai tidak didukung");
    }
    return l;
}

static Node *parse_not(P *p) {
    if (at(p, K_NOT)) {
        const Token *t = adv(p);
        Node *n = mk(p, N_UNARY, t);
        n->text = S(p, "not");
        n->a = parse_not(p);
        return n;
    }
    return parse_cmp(p);
}

static Node *parse_and(P *p) {
    Node *l = parse_not(p);
    while (at(p, K_AND)) {
        const Token *op = adv(p);
        l = binary(p, op, l, parse_not(p));
    }
    return l;
}

static Node *parse_or(P *p) {
    Node *l = parse_and(p);
    while (at(p, K_OR)) {
        const Token *op = adv(p);
        l = binary(p, op, l, parse_and(p));
    }
    return l;
}

static Node *parse_expr(P *p) {
    Node *l = parse_or(p);
    while (at(p, T_QQ)) {
        const Token *op = adv(p);
        l = binary(p, op, l, parse_or(p));
    }
    return l;
}

/* ---------- pernyataan ---------- */

static Node *ident_node(P *p, const Token *id) {
    Node *n = mk(p, N_IDENT, id);
    n->text = S(p, id->text);
    return n;
}

static Node *parse_pattern(P *p) {
    const Token *t = cur(p);
    switch (t->kind) {
    case T_INT: case T_FLOAT: case T_STRING: case K_TRUE: case K_FALSE: case K_NULL:
        return parse_primary(p);
    case T_IDENT: {
        adv(p);
        Node *n = mk(p, N_PATTERN, t);
        n->text = S(p, t->text);
        while (at(p, T_DOT) && peekk(p, 1)->kind == T_IDENT) { /* Enum.Varian atau alias.Enum.Varian */
            adv(p);
            const Token *nm = adv(p);
            size_t la = strlen(n->text), lb = strlen(nm->text);
            char *q = arena_alloc(p->ar, la + lb + 2);
            memcpy(q, n->text, la);
            q[la] = '.';
            memcpy(q + la + 1, nm->text, lb + 1);
            n->text = q;
        }
        if (at(p, T_LPAREN) && !strchr(n->text, '.'))
            fail_at(p, t, "MORC-P001", "tulis varian dengan nama enum: case Enum.Varian(...)", "pola dengan argumen harus berupa Enum.Varian");
        if (accept(p, T_LPAREN)) {
            do push(p, n, parse_pattern(p)); while (accept(p, T_COMMA));
            expect(p, T_RPAREN, "')'");
        }
        return n;
    }
    default: {
        char b[96];
        fail_at(p, t, "MORC-P001", NULL, "diharapkan pola, ditemukan %s", desc(t, b, sizeof b));
    }
    }
}

static Node *parse_if_chain(P *p) {
    const Token *t = adv(p); /* 'if' */
    Node *n = mk(p, N_IF, t);
    n->a = parse_expr(p);
    n->b = parse_block(p, t);
    if (at(p, K_OTHERWISE)) {
        const Token *o = adv(p);
        if (at(p, K_IF)) n->c = parse_if_chain(p);
        else n->c = parse_block(p, o);
    }
    return n;
}

static int is_decl_kw(TokKind k) {
    return k == K_MAKE || k == K_STRUCT || k == K_ENUM || k == K_TRAIT || k == K_IMPL || k == K_OWNED ||
           k == K_DATABASE || k == K_STATE || k == K_COMPUTED || k == K_WINDOW || k == K_IMPORT;
}

static Node *parse_assign_or_expr(P *p) {
    const Token *t = cur(p);
    if (t->kind == T_IDENT && peekk(p, 1)->kind == T_COLON) {
        adv(p);
        adv(p);
        Node *n = mk(p, N_ASSIGN, t);
        n->a = ident_node(p, t);
        n->b = parse_type(p);
        if (accept(p, T_ASSIGN)) n->c = parse_expr(p);
        end_stmt(p);
        return n;
    }
    Node *e = parse_expr(p);
    if (at(p, T_ASSIGN)) {
        if (e->kind != N_IDENT && e->kind != N_MEMBER && e->kind != N_INDEX)
            fail_at(p, cur(p), "MORC-P001", "sisi kiri '=' harus berupa nama, anggota (a.b), atau indeks (a[i])",
                    "sisi kiri assignment tidak valid");
        adv(p);
        Node *n = mk(p, N_ASSIGN, t);
        n->a = e;
        n->c = parse_expr(p);
        end_stmt(p);
        return n;
    }
    Node *n = mk(p, N_EXPRSTMT, t);
    n->a = e;
    end_stmt(p);
    return n;
}

static Node *parse_statement(P *p) {
    const Token *t = cur(p);
    Node *n;
    switch (t->kind) {
    case K_SHOW:
        adv(p);
        n = mk(p, N_SHOW, t);
        n->a = parse_expr(p);
        end_stmt(p);
        return n;
    case K_CONST: {
        adv(p);
        const Token *id = expect(p, T_IDENT, "nama konstanta");
        n = mk(p, N_ASSIGN, t);
        n->flags |= F_CONST;
        n->a = ident_node(p, id);
        if (accept(p, T_COLON)) n->b = parse_type(p);
        expect(p, T_ASSIGN, "'='");
        n->c = parse_expr(p);
        end_stmt(p);
        return n;
    }
    case K_GIVE:
        adv(p);
        n = mk(p, N_GIVE, t);
        if (!at(p, T_NEWLINE) && !at(p, T_EOF)) n->a = parse_expr(p);
        end_stmt(p);
        return n;
    case K_REQUIRE:
        if (peekk(p, 1)->kind == K_SECURITY)
            fail_at(p, t, "MORC-P001", "pindahkan direktif ke awal berkas, di level atas",
                    "direktif 'require security.…' hanya boleh di level atas");
        adv(p);
        n = mk(p, N_REQUIRE, t);
        n->a = parse_expr(p);
        end_stmt(p);
        return n;
    case K_ENSURE:
        adv(p);
        n = mk(p, N_ENSURE, t);
        n->a = parse_expr(p);
        end_stmt(p);
        return n;
    case K_STOP: case K_SKIP:
        adv(p);
        n = mk(p, t->kind == K_STOP ? N_STOP : N_SKIP, t);
        end_stmt(p);
        return n;
    case K_RUN: {
        adv(p);
        const Token *id = expect(p, T_IDENT, "nama window");
        n = mk(p, N_RUN, t);
        n->text = S(p, id->text);
        end_stmt(p);
        return n;
    }
    case K_IF:
        n = parse_if_chain(p);
        maybe_end(p, t, n);
        return n;
    case K_REPEAT:
        adv(p);
        n = mk(p, N_REPEAT, t);
        n->a = parse_expr(p);
        n->b = parse_block(p, t);
        maybe_end(p, t, n);
        return n;
    case K_WHILE:
        adv(p);
        n = mk(p, N_WHILE, t);
        n->a = parse_expr(p);
        n->b = parse_block(p, t);
        maybe_end(p, t, n);
        return n;
    case K_FOR: {
        adv(p);
        const Token *id = expect(p, T_IDENT, "nama variabel loop");
        expect(p, K_IN, "'in'");
        n = mk(p, N_FOR, t);
        n->text = S(p, id->text);
        n->a = parse_expr(p);
        n->b = parse_block(p, t);
        maybe_end(p, t, n);
        return n;
    }
    case K_MATCH: {
        adv(p);
        n = mk(p, N_MATCH, t);
        n->a = parse_expr(p);
        begin_body(p, t);
        if (!at(p, K_CASE)) {
            char b[96];
            fail_at(p, cur(p), "MORC-P001", NULL, "diharapkan 'case', ditemukan %s", desc(cur(p), b, sizeof b));
        }
        while (at(p, K_CASE)) {
            const Token *c = adv(p);
            Node *arm = mk(p, N_CASE, c);
            arm->a = parse_pattern(p);
            arm->b = parse_block(p, c);
            push(p, n, arm);
        }
        end_body(p);
        maybe_end(p, t, n);
        return n;
    }
    case K_UNSAFE:
        adv(p);
        n = mk(p, N_UNSAFE, t);
        n->b = parse_block(p, t);
        maybe_end(p, t, n);
        return n;
    case K_OTHERWISE:
        fail_at(p, t, "MORC-P004", NULL, "'otherwise' tanpa 'if' di depannya");
    case K_END:
        fail_at(p, t, "MORC-P003", NULL, "'end' tidak menutup pernyataan majemuk apa pun");
    case T_INDENT:
        fail_at(p, t, "MORC-P001", "indentasi hanya boleh bertambah setelah header blok (if, repeat, make, ...)",
                "indentasi tak terduga");
    case T_RESERVED:
        fail_at(p, t, "MORC-P001", "kata ini dicadangkan untuk fitur masa depan", "kata '%s' dicadangkan", t->text);
    default:
        if (t->kind == T_IDENT && !strcmp(t->text, "transaction") && peekk(p, 1)->kind == T_IDENT && peekk(p, 2)->kind == T_COLON) {
            adv(p);
            const Token *db = adv(p);
            adv(p);
            n = mk(p, N_TRANSACTION, t);
            n->text = S(p, db->text);
            n->b = parse_block(p, t);
            maybe_end(p, t, n);
            return n;
        }
        if (is_decl_kw(t->kind))
            fail_at(p, t, "MORC-P001", "pindahkan deklarasi ini ke level atas berkas",
                    "deklarasi '%s' hanya boleh di level atas", tok_kind_name(t->kind));
        return parse_assign_or_expr(p);
    }
}

/* ---------- UI ---------- */

static int widget_arg_start(TokKind k) {
    return k == T_STRING || k == T_INT || k == T_FLOAT || k == T_IDENT || k == T_LBRACK || k == T_LBRACE ||
           k == K_TRUE || k == K_FALSE || k == K_NULL;
}

static Node *parse_ui_items(P *p, const Token *hdr);

/* if/for di dalam tampilan UI: badan berupa item UI (widget), bukan pernyataan */
static Node *parse_ui_if_chain(P *p) {
    const Token *t = adv(p);
    Node *n = mk(p, N_IF, t);
    n->flags |= F_UI;
    n->a = parse_expr(p);
    n->b = parse_ui_items(p, t);
    if (at(p, K_OTHERWISE)) {
        const Token *o = adv(p);
        if (at(p, K_IF)) n->c = parse_ui_if_chain(p);
        else n->c = parse_ui_items(p, o);
    }
    return n;
}

static Node *parse_ui_items(P *p, const Token *hdr) {
    begin_body(p, hdr);
    Node *b = mk(p, N_BLOCK, &p->tv->v[p->i - 1]);
    while (!at(p, T_DEDENT) && !at(p, T_EOF)) {
        const Token *t = cur(p);
        Node *item;
        const Token *n1 = peekk(p, 1);
        if (t->kind == T_IDENT && n1->kind == T_ASSIGN) {
            adv(p);
            adv(p);
            item = mk(p, N_UIASSIGN, t);
            item->text = S(p, t->text);
            item->a = parse_expr(p);
            end_stmt(p);
        } else if (t->kind == T_IDENT &&
                   (n1->kind == T_NEWLINE || (n1->kind == T_COLON && peekk(p, 2)->kind == T_NEWLINE) ||
                    widget_arg_start(n1->kind))) {
            adv(p);
            item = mk(p, N_WIDGET, t);
            item->text = S(p, t->text);
            while (!at(p, T_NEWLINE) && !at(p, T_COLON) && !at(p, T_EOF)) {
                push(p, item, parse_expr(p));
                if (!accept(p, T_COMMA)) break;
            }
            if (accept(p, T_COLON)) item->b = !strcmp(t->text, "button") ? parse_block(p, t) : parse_ui_items(p, t); /* button = handler (pernyataan) */
            else end_stmt(p);
        } else if (t->kind == K_IF) {
            item = parse_ui_if_chain(p);
            maybe_end(p, t, item);
        } else if (t->kind == K_FOR) {
            adv(p);
            const Token *id = expect(p, T_IDENT, "nama variabel loop");
            expect(p, K_IN, "'in'");
            item = mk(p, N_FOR, t);
            item->flags |= F_UI;
            item->text = S(p, id->text);
            item->a = parse_expr(p);
            item->b = parse_ui_items(p, t);
            maybe_end(p, t, item);
        } else {
            item = parse_statement(p);
        }
        push(p, b, item);
    }
    end_body(p);
    return b;
}

/* ---------- deklarasi ---------- */

static Node *parse_params(P *p, Node *f) {
    expect(p, T_LPAREN, "'('");
    if (!at(p, T_RPAREN)) {
        do {
            const Token *id = expect(p, T_IDENT, "nama parameter");
            Node *pm = mk(p, N_PARAM, id);
            pm->text = S(p, id->text);
            if (accept(p, T_COLON)) pm->a = parse_type(p);
            push(p, f, pm);
        } while (accept(p, T_COMMA));
    }
    expect(p, T_RPAREN, "')'");
    return f;
}

static Node *parse_function(P *p) {
    const Token *m = adv(p);
    const Token *id = expect(p, T_IDENT, "nama fungsi");
    Node *f = mk(p, N_FUNC, m);
    f->text = S(p, id->text);
    parse_params(p, f);
    if (accept(p, T_ARROW)) f->a = parse_type(p);
    f->b = parse_block(p, m);
    maybe_end(p, m, f);
    return f;
}

static Node *parse_generics(P *p) {
    if (!at(p, T_LT)) return NULL;
    const Token *t = adv(p);
    Node *g = mk(p, N_TUPLE, t);
    do {
        const Token *id = expect(p, T_IDENT, "nama parameter tipe");
        push(p, g, ident_node(p, id));
    } while (accept(p, T_COMMA));
    expect(p, T_GT, "'>'");
    return g;
}

static Node *parse_struct_or_enum(P *p) {
    const Token *first = cur(p);
    int owned = accept(p, K_OWNED);
    const Token *kw = cur(p);
    if (kw->kind != K_STRUCT && kw->kind != K_ENUM)
        fail_at(p, kw, "MORC-P001", NULL, "setelah 'owned' diharapkan 'struct' atau 'enum'");
    adv(p);
    const Token *id = expect(p, T_IDENT, "nama tipe");
    Node *n = mk(p, kw->kind == K_STRUCT ? N_STRUCT : N_ENUM, first);
    n->text = S(p, id->text);
    if (owned) n->flags |= F_OWNED;
    n->a = parse_generics(p);
    begin_body(p, kw);
    while (!at(p, T_DEDENT) && !at(p, T_EOF)) {
        const Token *m = cur(p);
        const Token *name = expect(p, T_IDENT, kw->kind == K_STRUCT ? "nama field" : "nama varian");
        if (kw->kind == K_STRUCT) {
            Node *f = mk(p, N_FIELD, m);
            f->text = S(p, name->text);
            expect(p, T_COLON, "':'");
            f->a = parse_type(p);
            push(p, n, f);
        } else {
            Node *v = mk(p, N_VARIANT, m);
            v->text = S(p, name->text);
            if (accept(p, T_LPAREN)) {
                do push(p, v, parse_type(p)); while (accept(p, T_COMMA));
                expect(p, T_RPAREN, "')'");
            }
            push(p, n, v);
        }
        end_stmt(p);
    }
    end_body(p);
    maybe_end(p, first, n);
    return n;
}

static Node *parse_trait(P *p) {
    const Token *t = adv(p);
    const Token *id = expect(p, T_IDENT, "nama trait");
    Node *n = mk(p, N_TRAIT, t);
    n->text = S(p, id->text);
    n->a = parse_generics(p);
    begin_body(p, t);
    while (!at(p, T_DEDENT) && !at(p, T_EOF)) {
        const Token *m = expect(p, K_MAKE, "'make'");
        const Token *name = expect(p, T_IDENT, "nama fungsi");
        Node *sig = mk(p, N_FUNCSIG, m);
        sig->text = S(p, name->text);
        parse_params(p, sig);
        if (accept(p, T_ARROW)) sig->a = parse_type(p);
        end_stmt(p);
        push(p, n, sig);
    }
    end_body(p);
    maybe_end(p, t, n);
    return n;
}

static Node *parse_impl(P *p) {
    const Token *t = adv(p);
    Node *n = mk(p, N_IMPL, t);
    Node *ty = parse_type(p);
    if (accept(p, K_FOR)) {
        n->a = ty;
        n->b = parse_type(p);
    } else {
        n->b = ty;
    }
    begin_body(p, t);
    while (!at(p, T_DEDENT) && !at(p, T_EOF)) {
        if (!at(p, K_MAKE)) {
            char b[96];
            fail_at(p, cur(p), "MORC-P001", NULL, "di dalam 'impl' hanya boleh ada 'make', ditemukan %s",
                    desc(cur(p), b, sizeof b));
        }
        push(p, n, parse_function(p));
    }
    end_body(p);
    maybe_end(p, t, n);
    return n;
}

static int wordlike(TokKind k) {
    return k == T_IDENT || k == T_RESERVED || (k > K_FIRST_ && k < K_LAST_);
}

static Node *parse_directive(P *p) {
    const Token *t = adv(p);
    Node *n;
    if (t->kind == K_REQUIRE) {
        expect(p, K_SECURITY, "'security'");
        expect(p, T_DOT, "'.'");
        const Token *pr = expect(p, T_IDENT, "nama profil");
        static const char *PROFILES[] = {"standard", "strict", "server", "mobile", "desktop", "sandbox", "custom"};
        int ok = 0;
        for (size_t i = 0; i < sizeof PROFILES / sizeof PROFILES[0]; i++)
            if (strcmp(PROFILES[i], pr->text) == 0) ok = 1;
        if (!ok)
            fail_at(p, pr, "MORC-P001", "profil yang tersedia: standard, strict, server, mobile, desktop, sandbox, custom",
                    "profil keamanan '%s' tidak dikenal", pr->text);
        n = mk(p, N_SECURITY, t);
        n->text = S(p, pr->text);
    } else {
        n = mk(p, t->kind == K_ALLOW ? N_ALLOW : N_DENY, t);
        char buf[160] = "";
        for (;;) {
            const Token *w = cur(p);
            if (!wordlike(w->kind)) {
                char b[96];
                fail_at(p, w, "MORC-P001", NULL, "diharapkan nama izin, ditemukan %s", desc(w, b, sizeof b));
            }
            adv(p);
            size_t cl = strlen(buf);
            snprintf(buf + cl, sizeof buf - cl, "%s%s", cl ? "." : "", w->text);
            if (!accept(p, T_DOT)) break;
        }
        n->text = S(p, buf);
    }
    end_stmt(p);
    return n;
}

static Node *parse_top_item(P *p, int *seen_other) {
    const Token *t = cur(p);
    int is_dir = t->kind == K_ALLOW || t->kind == K_DENY ||
                 (t->kind == K_REQUIRE && peekk(p, 1)->kind == K_SECURITY);
    if (is_dir) {
        if (*seen_other)
            fail_at(p, t, "MORC-P001", "pindahkan direktif keamanan ke awal berkas",
                    "direktif keamanan harus berada sebelum deklarasi atau pernyataan lain");
        return parse_directive(p);
    }
    if (t->kind == K_IMPORT) {
        if (*seen_other)
            fail_at(p, t, "MORC-P001", "pindahkan semua 'import' ke awal berkas (boleh bercampur dengan direktif keamanan)",
                    "'import' harus berada di awal berkas, sebelum deklarasi atau pernyataan lain");
        adv(p);
        Node *imp = mk(p, N_IMPORT, t);
        if (!at(p, T_STRING)) {
            char b[96];
            fail_at(p, cur(p), "MORC-P001", "contoh: import \"util.morc\"  atau  import \"util.morc\" as u",
                    "diharapkan path modul (string), ditemukan %s", desc(cur(p), b, sizeof b));
        }
        imp->a = parse_primary(p);
        if (at(p, T_IDENT) && !strcmp(cur(p)->text, "as")) {
            adv(p);
            imp->text = S(p, expect(p, T_IDENT, "nama alias")->text);
        }
        end_stmt(p);
        return imp;
    }
    *seen_other = 1;
    Node *n;
    /* 'app' bersifat kontekstual: deklarasi hanya bila diikuti string (app "Judul"). */
    if (t->kind == T_IDENT && strcmp(t->text, "app") == 0 && peekk(p, 1)->kind == T_STRING) {
        adv(p);
        n = mk(p, N_APP, t);
        n->a = parse_primary(p);
        end_stmt(p);
        return n;
    }
    switch (t->kind) {
    case K_MAKE: return parse_function(p);
    case K_STRUCT: case K_ENUM: case K_OWNED: return parse_struct_or_enum(p);
    case K_TRAIT: return parse_trait(p);
    case K_IMPL: return parse_impl(p);
    case K_DATABASE: {
        adv(p);
        const Token *id = expect(p, T_IDENT, "nama database");
        expect(p, T_ASSIGN, "'='");
        expect(p, K_CONNECT, "'connect'");
        n = mk(p, N_DATABASE, t);
        n->text = S(p, id->text);
        n->a = parse_expr(p);
        end_stmt(p);
        return n;
    }
    case K_STATE: case K_COMPUTED: {
        adv(p);
        const Token *id = expect(p, T_IDENT, "nama");
        n = mk(p, t->kind == K_STATE ? N_STATE : N_COMPUTED, t);
        n->text = S(p, id->text);
        if (accept(p, T_COLON)) n->b = parse_type(p);
        expect(p, T_ASSIGN, "'='");
        n->a = parse_expr(p);
        end_stmt(p);
        return n;
    }
    case K_WINDOW: {
        adv(p);
        const Token *id = expect(p, T_IDENT, "nama window");
        expect(p, T_COLON, "':'");
        n = mk(p, N_WINDOW, t);
        n->text = S(p, id->text);
        n->a = parse_ui_items(p, t);
        maybe_end(p, t, n);
        return n;
    }
    default: return parse_statement(p);
    }
}

Node *parse_program(const TokenVec *tv, MorcDiagList *dl, MorcArena *ar) {
    P p;
    memset(&p, 0, sizeof p);
    p.tv = tv;
    p.dl = dl;
    p.ar = ar;
    p.file = dl->cur;
    if (setjmp(p.jb)) return NULL;
    Node *prog = arena_alloc(ar, sizeof *prog);
    prog->kind = N_PROGRAM;
    prog->line = prog->col = 1;
    prog->file = p.file;
    int seen_other = 0;
    while (!at(&p, T_EOF)) {
        if (at(&p, T_NEWLINE)) { adv(&p); continue; }
        push(&p, prog, parse_top_item(&p, &seen_other));
    }
    return prog;
}

Node *parse_type_text(const char *text, MorcDiagList *dl, MorcArena *ar) {
    TokenVec tv;
    memset(&tv, 0, sizeof tv);
    lex_fragment(text, strlen(text), 1, 1, dl, &tv);
    P p;
    memset(&p, 0, sizeof p);
    p.tv = &tv;
    p.dl = dl;
    p.ar = ar;
    Node *t = NULL;
    if (!setjmp(p.jb)) {
        t = parse_type(&p);
        if (!at(&p, T_EOF)) t = NULL;
    }
    tokens_free(&tv);
    return t;
}
