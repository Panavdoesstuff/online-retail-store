/* The layout around every page, plus small HTML helpers. */
#include "web.h"

#include <ctype.h>
#include <string.h>
#include <strings.h>

/* Messages shown after a redirect. The URL carries only the key, so a crafted
 * link can't put its own text on the page. */
static const struct { const char *key, *text; } messages[] = {
    { "added",    "Added to your cart." },
    { "cart",     "Cart updated." },
    { "stock",    "There isn't enough stock for that quantity." },
    { "login",    "Please log in to continue." },
    { "welcome",  "Your account is ready." },
    { "bye",      "You are logged out." },
    { "saved",    "Product saved." },
    { "deleted",  "Product deleted." },
    { "status",   "Order status updated." },
    { "nochange", "That order has already moved on, so nothing was changed." },
};

static void nav(const char *href, const char *label)
{
    out("<a href=\"%s\"%s>%s</a>", href, strcmp(path, href) == 0 ? " aria-current=\"page\"" : "", label);
}

void page_start(const char *title)
{
    out("<!DOCTYPE html><html lang=\"en\"><head><meta charset=\"utf-8\">"
        "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">"
        "<title>%s - Retail Store</title><link rel=\"stylesheet\" href=\"/static/style.css\">"
        "</head><body><header><a class=\"brand\" href=\"/\">Retail Store</a><nav>", esc(title));
    nav("/", "Shop");
    if (me.admin) {
        nav("/admin", "Dashboard");
        nav("/admin/products", "Products");
        nav("/admin/orders", "Orders");
        nav("/admin/customers", "Customers");
        nav("/admin/activity", "Activity");
    } else if (me.id) {
        nav("/cart", "Cart");
        nav("/orders", "My orders");
    }
    out("</nav><div class=\"account\">");
    if (me.id) {
        out("<span>%s</span><form method=\"post\" action=\"/logout\">", esc(me.name));
        csrf_field();
        out("<button class=\"link\">Log out</button></form>");
    } else {
        nav("/login", "Log in");
        nav("/register", "Sign up");
    }
    out("</div></header><main><h1>%s</h1>", esc(title));
    for (size_t i = 0; i < sizeof messages / sizeof *messages; i++)
        if (strcmp(query("msg"), messages[i].key) == 0)
            out("<p class=\"notice\" role=\"status\">%s</p>", messages[i].text);
}

void page_end(void)
{
    out("</main></body></html>");
    http_finish(200);
}

void page_error(int status, const char *title, const char *message)
{
    page_start(title);
    out("<p>%s</p><p><a href=\"/\">Back to the shop</a></p></main></body></html>", esc(message));
    http_finish(status);
}

void page_alert(const char *message)
{
    if (message)
        out("<p class=\"alert\" role=\"alert\">%s</p>", esc(message));
}

void csrf_field(void) { out("<input type=\"hidden\" name=\"csrf\" value=\"%s\">", me.csrf); }

const char *money(long long paise) { return format("&#8377;%lld.%02lld", paise / 100, paise % 100); }

const char *badge(const char *status)
{
    char *cls = strdup(status);
    for (char *c = cls; *c; c++)
        *c = (char)tolower((unsigned char)*c);
    return format("<span class=\"badge %s\">%s</span>", cls, cls);
}
