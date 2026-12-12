#include "common.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_PARAMS 12

static long long last_id;

static void default_on_error(const char *message)
{
    fprintf(stderr, "database error: %s\n", message);
    exit(1);
}
void (*db_on_error)(const char *) = default_on_error;

MYSQL *db_connect(void)
{
    MYSQL *db = mysql_init(NULL);
    unsigned int timeout = 5;
    if (!db) {
        db_on_error("out of memory");
        return NULL;
    }
    mysql_options(db, MYSQL_OPT_CONNECT_TIMEOUT, &timeout);
    mysql_options(db, MYSQL_SET_CHARSET_NAME, "utf8mb4");
    /* CLIENT_FOUND_ROWS: db_exec returns rows matched, even if nothing changed */
    if (!mysql_real_connect(db, getenv("DB_HOST"), getenv("DB_USER"), getenv("DB_PASSWORD"),
                            getenv("DB_NAME"), 0, NULL, CLIENT_FOUND_ROWS)) {
        db_on_error(mysql_error(db));
        mysql_close(db);
        return NULL;
    }
    return db;
}

/* Prepares and runs one statement. Values are always sent separately from the
 * SQL text, which is what prevents SQL injection. */
static MYSQL_STMT *run(MYSQL *db, const char *sql, const char *types, va_list ap)
{
    MYSQL_BIND bind[MAX_PARAMS];
    long long ints[MAX_PARAMS];
    size_t n = strlen(types);
    MYSQL_STMT *st = mysql_stmt_init(db);

    if (!st) {
        db_on_error("out of memory");
        return NULL;
    }
    if (n > MAX_PARAMS || mysql_stmt_prepare(st, sql, strlen(sql)))
        goto fail;
    if (mysql_stmt_param_count(st) != n) {
        db_on_error("wrong number of query parameters");
        mysql_stmt_close(st);
        return NULL;
    }

    memset(bind, 0, sizeof bind);
    for (size_t i = 0; i < n; i++) {
        if (types[i] == 'i') {
            ints[i] = va_arg(ap, long long);
            bind[i].buffer_type = MYSQL_TYPE_LONGLONG;
            bind[i].buffer = &ints[i];
        } else {
            const char *s = va_arg(ap, const char *);
            bind[i].buffer_type = MYSQL_TYPE_STRING;
            bind[i].buffer = (void *)s;
            bind[i].buffer_length = strlen(s);
        }
    }
    if ((n && mysql_stmt_bind_param(st, bind)) || mysql_stmt_execute(st))
        goto fail;
    return st;

fail:
    db_on_error(mysql_stmt_error(st));
    mysql_stmt_close(st);
    return NULL;
}

Result *db_query(MYSQL *db, const char *sql, const char *types, ...)
{
    va_list ap;
    va_start(ap, types);
    MYSQL_STMT *st = run(db, sql, types, ap);
    va_end(ap);
    if (!st)
        return NULL;

    /* Ask MySQL for the longest value in each column so buffers always fit. */
    bool update_max = true;
    mysql_stmt_attr_set(st, STMT_ATTR_UPDATE_MAX_LENGTH, &update_max);
    if (mysql_stmt_store_result(st)) {
        db_on_error(mysql_stmt_error(st));
        mysql_stmt_close(st);
        return NULL;
    }

    Result *r = calloc(1, sizeof *r);
    MYSQL_RES *meta = mysql_stmt_result_metadata(st);
    if (!r || !meta)
        abort();
    r->cols = (int)mysql_num_fields(meta);
    r->rows = (int)mysql_stmt_num_rows(st);
    r->cells = calloc((size_t)r->rows * r->cols + 1, sizeof *r->cells);

    MYSQL_BIND *out = calloc(r->cols, sizeof *out);
    unsigned long *len = calloc(r->cols, sizeof *len);
    bool *null = calloc(r->cols, sizeof *null);
    if (!r->cells || !out || !len || !null)
        abort();
    for (int c = 0; c < r->cols; c++) {
        MYSQL_FIELD *f = mysql_fetch_field_direct(meta, c);
        /* max_length covers text; 32 is enough for any number or date */
        unsigned long size = (f->max_length > 32 ? f->max_length : 32) + 1;
        out[c].buffer_type = MYSQL_TYPE_STRING;
        out[c].buffer = malloc(size);
        out[c].buffer_length = size;
        out[c].length = &len[c];
        out[c].is_null = &null[c];
        if (!out[c].buffer)
            abort();
    }
    mysql_stmt_bind_result(st, out);
    for (int row = 0; row < r->rows && mysql_stmt_fetch(st) == 0; row++)
        for (int c = 0; c < r->cols; c++)
            if (!null[c])
                r->cells[row * r->cols + c] = strndup(out[c].buffer, len[c]);

    for (int c = 0; c < r->cols; c++)
        free(out[c].buffer);
    free(out);
    free(len);
    free(null);
    mysql_free_result(meta);
    mysql_stmt_close(st);
    return r;
}

long long db_exec(MYSQL *db, const char *sql, const char *types, ...)
{
    va_list ap;
    va_start(ap, types);
    MYSQL_STMT *st = run(db, sql, types, ap);
    va_end(ap);
    if (!st)
        return -1;
    long long matched = (long long)mysql_stmt_affected_rows(st);
    last_id = (long long)mysql_stmt_insert_id(st);
    mysql_stmt_close(st);
    return matched;
}

void db_command(MYSQL *db, const char *sql)
{
    if (mysql_query(db, sql))
        db_on_error(mysql_error(db));
}

long long db_last_id(void) { return last_id; }

const char *cell(const Result *r, int row, int col)
{
    const char *s = r->cells[row * r->cols + col];
    return s ? s : "";
}

long long cell_int(const Result *r, int row, int col) { return atoll(cell(r, row, col)); }

void result_free(Result *r)
{
    if (!r)
        return;
    for (int i = 0; i < r->rows * r->cols; i++)
        free(r->cells[i]);
    free(r->cells);
    free(r);
}

void order_event(MYSQL *db, long long order_id, const char *status, const char *note)
{
    db_exec(db, "INSERT INTO order_events (order_id, status, note) VALUES (?, ?, ?)", "iss",
            order_id, status, note);
}

void order_cancel(MYSQL *db, long long order_id, const char *payment_status, const char *note)
{
    /* Products are always locked in id order, here and at checkout, so two
     * transactions can't deadlock waiting for each other's products. */
    Result *items = db_query(db,
        "SELECT product_id, quantity FROM order_items WHERE order_id = ? ORDER BY product_id",
        "i", order_id);
    for (int i = 0; i < items->rows; i++)
        db_exec(db, "UPDATE products SET stock = stock + ? WHERE id = ?", "ii",
                cell_int(items, i, 1), cell_int(items, i, 0));
    result_free(items);
    db_exec(db, "UPDATE orders SET status = 'CANCELLED' WHERE id = ?", "i", order_id);
    db_exec(db, "UPDATE payments SET status = ? WHERE order_id = ?", "si", payment_status, order_id);
    order_event(db, order_id, "CANCELLED", note);
}
