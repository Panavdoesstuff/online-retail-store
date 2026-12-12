/* Code shared by the website (store.cgi), the order daemon (orderd) and mkadmin. */
#ifndef COMMON_H
#define COMMON_H

#include <mysql.h>
#include <stdbool.h>
#include <stddef.h>

#define SOCKET_PATH  "/run/store/orderd.sock"
#define ACTIVITY_LOG "/var/log/store/activity.log"

/* ---- db.c: small wrapper around MySQL prepared statements ---- */
typedef struct {
    int rows, cols;
    char **cells;               /* rows * cols strings; NULL becomes "" */
} Result;

/* Called on any database error. The default prints the error and exits. If a
 * handler returns instead, the failing function returns NULL or -1. */
extern void (*db_on_error)(const char *message);

MYSQL *db_connect(void);
/* types has one letter per '?': 's' = const char *, 'i' = long long */
Result *db_query(MYSQL *db, const char *sql, const char *types, ...);
long long db_exec(MYSQL *db, const char *sql, const char *types, ...); /* rows matched */
void db_command(MYSQL *db, const char *sql);       /* START TRANSACTION, COMMIT, ROLLBACK */
long long db_last_id(void);
const char *cell(const Result *r, int row, int col);
long long cell_int(const Result *r, int row, int col);
void result_free(Result *r);

/* Puts an order's items back in stock and records why it was cancelled.
 * Call it inside a transaction that has already locked the order row. */
void order_cancel(MYSQL *db, long long order_id, const char *payment_status, const char *note);
void order_event(MYSQL *db, long long order_id, const char *status, const char *note);

/* ---- util.c ---- */
char *format(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void random_hex(char *out, size_t bytes);          /* writes bytes*2 chars + NUL */
bool parse_int(const char *s, long long min, long long max, long long *out);

/* ---- activity.c: log file shared by many processes, protected by fcntl locks ---- */
void activity(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
char *activity_tail(size_t max_bytes);

/* ---- password.c ---- */
char *password_hash(const char *password);         /* NULL on failure */
bool password_check(const char *password, const char *hash);

#endif
