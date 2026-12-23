#include "morc/limits.h"
#include "morc/rt.h"
#include "morc/util.h"
#include <limits.h>
#include <stdlib.h>
#include <string.h>

#ifndef MORC_NO_SQLITE
#include "sqlite3.h"

typedef struct DbConn DbConn;
struct DbConn {
    sqlite3 *db;
    DbConn *next;
};

static DbConn *conns_of(I *it) { return (DbConn *)it->conns; }

Val *db_open(I *it, const Node *at, Val *path) {
    perm_check(it, at, "database");
    if (path->t != V_STR) rt_fail(it, at, "MORC-T001", "connect butuh path String, bukan %s", tname(path));
    sqlite3 *db = NULL;
    int rc = sqlite3_open_v2(path->s, &db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, NULL);
    if (rc != SQLITE_OK) {
        char msg[256];
        snprintf(msg, sizeof msg, "%s", db ? sqlite3_errmsg(db) : sqlite3_errstr(rc));
        if (db) sqlite3_close(db);
        rt_fail(it, at, "MORC-D004", "tidak dapat membuka database '%s': %s", path->s, msg);
    }
    {
        size_t mb = morc_env_limit("MORC_MAX_DB_BYTES", MORC_DEFAULT_MAX_DB_BYTES);
        sqlite3_limit(db, SQLITE_LIMIT_LENGTH, mb > (size_t)INT_MAX ? INT_MAX : (int)mb); /* nilai tunggal terlalu besar -> galat SQLite */
    }
    sqlite3_busy_timeout(db, 3000);
    sqlite3_exec(db, "PRAGMA foreign_keys=ON", NULL, NULL, NULL);
    DbConn *c = morc_xmalloc(sizeof *c);
    c->db = db;
    c->next = conns_of(it);
    it->conns = c;
    Val *v = nv(it, V_DB);
    v->ptr = c;
    v->s = arena_strdup(it->ar, path->s);
    v->n = strlen(path->s);
    return v;
}

void db_close_all(I *it) {
    DbConn *c = conns_of(it);
    while (c) {
        DbConn *nx = c->next;
        if (c->db) sqlite3_close_v2(c->db); /* transaksi yang belum di-commit dibatalkan oleh SQLite */
        free(c);
        c = nx;
    }
    it->conns = NULL;
}

static DbConn *need_db(I *it, const Node *at, Val *db) {
    if (db->t != V_DB) rt_fail(it, at, "MORC-T001", "'sql' membutuhkan nilai database (dari 'database x = connect ...'), bukan %s", tname(db));
    DbConn *c = db->ptr;
    if (!c || !c->db) rt_fail(it, at, "MORC-D004", "koneksi database sudah ditutup");
    return c;
}

static Val *column_value(I *it, sqlite3_stmt *st, int i) {
    switch (sqlite3_column_type(st, i)) {
    case SQLITE_INTEGER: return mk_int(it, sqlite3_column_int64(st, i));
    case SQLITE_FLOAT: return mk_float(it, sqlite3_column_double(st, i));
    case SQLITE_TEXT: return mk_str(it, (const char *)sqlite3_column_text(st, i), (size_t)sqlite3_column_bytes(st, i));
    case SQLITE_BLOB: return mk_str(it, (const char *)sqlite3_column_blob(st, i), (size_t)sqlite3_column_bytes(st, i));
    default: return mk_null(it);
    }
}

Val *db_exec(I *it, const Node *at, Val *dbv, const char *sql, const char **pnames, Val **pvals, size_t np) {
    DbConn *c = need_db(it, at, dbv);
    const char *tail = sql;
    Val *result = NULL;
    char err[320];
#define SQL_FAIL(code, ...) do { snprintf(err, sizeof err, __VA_ARGS__); if (st) sqlite3_finalize(st); rt_fail(it, at, code, "%s", err); } while (0)
    while (tail && *tail) {
        sqlite3_stmt *st = NULL;
        int rc = sqlite3_prepare_v2(c->db, tail, -1, &st, &tail);
        if (rc != SQLITE_OK) SQL_FAIL("MORC-D001", "%s", sqlite3_errmsg(c->db));
        if (!st) continue; /* hanya spasi/komentar */
        int cnt = sqlite3_bind_parameter_count(st);
        for (int i = 1; i <= cnt; i++) {
            const char *nm = sqlite3_bind_parameter_name(st, i);
            if (!nm || nm[0] != ':') SQL_FAIL("MORC-D002", "parameter posisional tidak didukung; gunakan :nama");
            size_t k;
            for (k = 0; k < np; k++) if (!strcmp(pnames[k], nm + 1)) break;
            if (k == np) SQL_FAIL("MORC-D002", "parameter SQL '%s' tidak terikat", nm);
            Val *v = pvals[k];
            switch (v->t) {
            case V_NULL: rc = sqlite3_bind_null(st, i); break;
            case V_INT: rc = sqlite3_bind_int64(st, i, v->i); break;
            case V_FLOAT: rc = sqlite3_bind_double(st, i, v->f); break;
            case V_BOOL: rc = sqlite3_bind_int(st, i, v->b); break;
            case V_STR: rc = sqlite3_bind_text64(st, i, v->s, v->n, SQLITE_TRANSIENT, SQLITE_UTF8); break;
            default: SQL_FAIL("MORC-T001", "nilai bertipe %s tidak dapat dipakai sebagai parameter SQL '%s'", tname(v), nm);
            }
            if (rc != SQLITE_OK) SQL_FAIL("MORC-D001", "gagal mengikat parameter '%s': %s", nm, sqlite3_errmsg(c->db));
        }
        int ncol = sqlite3_column_count(st);
        if (ncol > 0) {
            Val *rows = nv(it, V_ARR);
            const size_t max_rows = morc_env_limit("MORC_MAX_DB_ROWS", MORC_DEFAULT_MAX_DB_ROWS);
            const size_t max_bytes = morc_env_limit("MORC_MAX_DB_BYTES", MORC_DEFAULT_MAX_DB_BYTES);
            size_t nrows = 0, used = 0;
            while ((rc = sqlite3_step(st)) == SQLITE_ROW) {
                if (nrows >= max_rows)
                    SQL_FAIL("MORC-D005", "hasil query melebihi batas %zu baris (persempit dengan WHERE/LIMIT; atur MORC_MAX_DB_ROWS)", max_rows);
                size_t row_bytes = sizeof(Val) + (size_t)ncol * (2 * sizeof(Val) + 3 * sizeof(void *));
                for (int i = 0; i < ncol; i++) {
                    int ty = sqlite3_column_type(st, i);
                    if (ty == SQLITE_TEXT || ty == SQLITE_BLOB) {
                        size_t nb = (size_t)sqlite3_column_bytes(st, i);
                        if (nb > max_bytes - (row_bytes < max_bytes ? row_bytes : max_bytes)) row_bytes = max_bytes; /* jenuh: pasti melebihi */
                        else row_bytes += nb;
                    }
                }
                if (row_bytes > max_bytes || used > max_bytes - row_bytes)
                    SQL_FAIL("MORC-D005", "hasil query melebihi batas %zu byte (persempit dengan WHERE/LIMIT; atur MORC_MAX_DB_BYTES)", max_bytes);
                used += row_bytes;
                nrows++;
                Val *rec = nv(it, V_REC);
                for (int i = 0; i < ncol; i++) {
                    const char *cn = sqlite3_column_name(st, i);
                    char nm[160];
                    snprintf(nm, sizeof nm, "%s", cn ? cn : "?");
                    for (int d = 2; rec_get(rec, nm); d++) snprintf(nm, sizeof nm, "%s_%d", cn ? cn : "?", d);
                    grow(it, rec);
                    rec->fnames[rec->cnt] = arena_strdup(it->ar, nm);
                    rec->v[rec->cnt++] = column_value(it, st, i);
                }
                seq_push(it, rows, rec);
            }
            if (rc != SQLITE_DONE) SQL_FAIL("MORC-D001", "%s", sqlite3_errmsg(c->db));
            result = rows;
        } else {
            while ((rc = sqlite3_step(st)) == SQLITE_ROW) { /* DML tanpa kolom */ }
            if (rc != SQLITE_DONE) SQL_FAIL("MORC-D001", "%s", sqlite3_errmsg(c->db));
            result = mk_int(it, sqlite3_changes(c->db));
        }
        sqlite3_finalize(st);
    }
#undef SQL_FAIL
    return result ? result : mk_int(it, 0);
}

void db_tx(I *it, const Node *at, Val *dbv, int op) {
    DbConn *c = need_db(it, at, dbv);
    char *msg = NULL;
    if (sqlite3_exec(c->db, op == 0 ? "BEGIN" : "COMMIT", NULL, NULL, &msg) != SQLITE_OK) {
        char buf[256];
        snprintf(buf, sizeof buf, "%s", msg ? msg : "kesalahan transaksi");
        sqlite3_free(msg);
        rt_fail(it, at, "MORC-D001", "%s", buf);
    }
}

#else /* build tanpa SQLite */

Val *db_open(I *it, const Node *at, Val *path) {
    (void)path;
    rt_fail(it, at, "MORC-R005", "MORC ini dibangun tanpa SQLite (MORC_NO_SQLITE); fitur database tidak tersedia");
}
Val *db_exec(I *it, const Node *at, Val *dbv, const char *sql, const char **pn, Val **pv, size_t np) {
    (void)dbv; (void)sql; (void)pn; (void)pv; (void)np;
    rt_fail(it, at, "MORC-R005", "MORC ini dibangun tanpa SQLite (MORC_NO_SQLITE); fitur database tidak tersedia");
}
void db_tx(I *it, const Node *at, Val *dbv, int op) {
    (void)dbv; (void)op;
    rt_fail(it, at, "MORC-R005", "MORC ini dibangun tanpa SQLite (MORC_NO_SQLITE); fitur database tidak tersedia");
}
void db_close_all(I *it) { (void)it; }
#endif
