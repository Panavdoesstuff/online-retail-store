/* Shared by the website's source files. Apache starts one store.cgi process per
 * request, so globals belong to a single request and memory is freed on exit. */
#ifndef WEB_H
#define WEB_H

#include "common.h"

extern MYSQL *db;

/* The logged-in user; id is 0 for visitors. */
extern struct user {
    long long id;
    const char *name;
    const char *csrf;
    bool admin;
} me;

/* ---- http.c ---- */
extern const char *path;                    /* e.g. "/cart" */
extern bool is_post;
void http_read_request(void);
const char *query(const char *name);        /* value from the URL, or "" */
const char *form(const char *name);         /* value from the POST body, or "" */
const char *form_trim(const char *name);    /* same, without surrounding spaces */
const char *cookie(const char *name);
void set_cookie(const char *name, const char *value, long max_age);
void out(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
const char *esc(const char *s);             /* makes text safe to put in HTML */
const char *url_encode(const char *s);
_Noreturn void http_finish(int status);     /* sends everything out() collected */
_Noreturn void redirect(const char *to);

/* ---- page.c ---- */
void page_start(const char *title);
_Noreturn void page_end(void);
_Noreturn void page_error(int status, const char *title, const char *message);
void page_alert(const char *message);       /* error box above a form */
void csrf_field(void);
const char *money(long long paise);
const char *badge(const char *status);

/* ---- session.c ---- */
void session_load(void);
void session_start(long long user_id);
void session_end(void);
void require_login(void);
void require_admin(void);
void require_csrf(void);

/* ---- pages ---- */
void shop_page(void);
void cart_page(void);
void cart_add(void);
void cart_update(void);
void checkout_page(void);
void orders_page(void);
void order_page(void);
void login_page(void);
void register_page(void);
void logout(void);
void admin_dashboard(void);
void admin_products(void);
void admin_product(void);
void admin_product_delete(void);
void admin_orders(void);
void admin_order_status(void);
void admin_customers(void);
void admin_activity(void);

#endif
