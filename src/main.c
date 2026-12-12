/* store.cgi: connects to MySQL, works out who is asking, and picks the page. */
#include "web.h"

#include <locale.h>
#include <stdio.h>
#include <string.h>

MYSQL *db;

static void show_database_error(const char *message)
{
    static bool failed;
    fprintf(stderr, "store.cgi: database error: %s\n", message);    /* Apache's log */
    if (failed)
        return;
    failed = true;
    /* Exiting drops the connection, which rolls back any open transaction. */
    page_error(500, "Something went wrong", "The store had a problem. Please try again in a moment.");
}

static const struct { const char *path; void (*handler)(void); } routes[] = {
    { "/",                     shop_page },
    { "/cart",                 cart_page },
    { "/cart/add",             cart_add },
    { "/cart/update",          cart_update },
    { "/checkout",             checkout_page },
    { "/orders",               orders_page },
    { "/order",                order_page },
    { "/login",                login_page },
    { "/register",             register_page },
    { "/logout",               logout },
    { "/admin",                admin_dashboard },
    { "/admin/products",       admin_products },
    { "/admin/product",        admin_product },
    { "/admin/product/delete", admin_product_delete },
    { "/admin/orders",         admin_orders },
    { "/admin/order/status",   admin_order_status },
    { "/admin/customers",      admin_customers },
    { "/admin/activity",       admin_activity },
};

int main(void)
{
    setlocale(LC_CTYPE, "C.UTF-8");         /* needed to check that input is UTF-8 */
    db_on_error = show_database_error;
    http_read_request();
    db = db_connect();
    session_load();

    for (size_t i = 0; i < sizeof routes / sizeof *routes; i++) {
        if (strcmp(path, routes[i].path) == 0) {
            if (strncmp(path, "/admin", 6) == 0)
                require_admin();            /* guards every admin page in one place */
            routes[i].handler();
        }
    }
    page_error(404, "Page not found", "There is nothing at this address.");
}
