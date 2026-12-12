/* Admin pages. main.c checks the user is an admin before calling any of these. */
#include "web.h"

#include <stdio.h>
#include <string.h>

static void tile(const char *label, const char *value)
{
    out("<div class=\"card tile\"><small>%s</small><strong>%s</strong></div>", label, value);
}

void admin_dashboard(void)
{
    Result *t = db_query(db,
        "SELECT (SELECT COALESCE(SUM(amount), 0) FROM payments WHERE status = 'PAID'),"
        " (SELECT COALESCE(SUM(p.amount), 0) FROM payments p JOIN orders o ON o.id = p.order_id"
        "  WHERE p.status = 'PAID' AND o.created_at >= CURDATE()),"
        " (SELECT COUNT(*) FROM orders WHERE status = 'CONFIRMED'),"
        " (SELECT COALESCE(SUM(price * stock), 0) FROM products WHERE active = 1)", "");
    Result *days = db_query(db,
        "SELECT DATE(o.created_at) AS day, COUNT(*), SUM(p.amount) FROM orders o JOIN payments p ON p.order_id = o.id "
        "WHERE p.status = 'PAID' AND o.created_at >= CURDATE() - INTERVAL 13 DAY GROUP BY day ORDER BY day DESC", "");
    Result *top = db_query(db,
        "SELECT MAX(i.name), SUM(i.quantity) AS sold, SUM(i.quantity * i.price) AS revenue FROM order_items i "
        "JOIN payments p ON p.order_id = i.order_id WHERE p.status = 'PAID' "
        "GROUP BY i.product_id ORDER BY revenue DESC LIMIT 5", "");
    Result *low = db_query(db,
        "SELECT id, name, stock FROM products WHERE active = 1 AND stock <= low_stock ORDER BY stock, name", "");

    page_start("Dashboard");
    out("<div class=\"tiles\">");
    tile("Total revenue", money(cell_int(t, 0, 0)));
    tile("Revenue today", money(cell_int(t, 0, 1)));
    tile("Orders to ship", cell(t, 0, 2));
    tile("Value of stock", money(cell_int(t, 0, 3)));
    out("</div><section class=\"card\"><h2>Sales in the last 14 days</h2>");
    long long best = 1;
    for (int i = 0; i < days->rows; i++)
        if (cell_int(days, i, 2) > best)
            best = cell_int(days, i, 2);
    if (!days->rows)
        out("<p>No paid orders yet.</p>");
    else
        out("<div class=\"scroll\"><table><thead><tr><th>Day</th><th class=\"num\">Orders</th><th class=\"num\">Revenue</th>"
            "<th class=\"bar\"></th></tr></thead><tbody>");
    for (int i = 0; i < days->rows; i++)
        out("<tr><td>%s</td><td class=\"num\">%s</td><td class=\"num\">%s</td>"
            "<td class=\"bar\"><progress value=\"%lld\" max=\"%lld\"></progress></td></tr>",
            cell(days, i, 0), cell(days, i, 1), money(cell_int(days, i, 2)), cell_int(days, i, 2), best);
    if (days->rows)
        out("</tbody></table></div>");
    out("</section><div class=\"split\"><section class=\"card\"><h2>Best sellers</h2><ul class=\"plain\">");
    for (int i = 0; i < top->rows; i++)
        out("<li><span>%s (%s sold)</span><span>%s</span></li>", esc(cell(top, i, 0)), cell(top, i, 1),
            money(cell_int(top, i, 2)));
    if (!top->rows)
        out("<li>Nothing sold yet.</li>");
    out("</ul></section><section class=\"card\"><h2>Low stock</h2><ul class=\"plain\">");
    for (int i = 0; i < low->rows; i++)
        out("<li><a href=\"/admin/product?id=%s\">%s</a><span class=\"stock low\">%s left</span></li>",
            cell(low, i, 0), esc(cell(low, i, 1)), cell(low, i, 2));
    if (!low->rows)
        out("<li>Everything is well stocked.</li>");
    out("</ul></section></div>");
    page_end();
}

void admin_products(void)
{
    Result *r = db_query(db, "SELECT id, name, category, price, stock, low_stock FROM products WHERE active = 1 ORDER BY name", "");
    page_start("Products");
    out("<p><a class=\"button\" href=\"/admin/product\">Add a product</a></p><div class=\"scroll\"><table><thead><tr>"
        "<th>Name</th><th>Category</th><th class=\"num\">Price</th><th class=\"num\">Stock</th><th></th></tr></thead><tbody>");
    for (int i = 0; i < r->rows; i++) {
        out("<tr><td><a href=\"/admin/product?id=%s\">%s</a></td><td>%s</td><td class=\"num\">%s</td>"
            "<td class=\"num%s\">%s</td><td><form method=\"post\" action=\"/admin/product/delete\">",
            cell(r, i, 0), esc(cell(r, i, 1)), esc(cell(r, i, 2)), money(cell_int(r, i, 3)),
            cell_int(r, i, 4) <= cell_int(r, i, 5) ? " stock low" : "", cell(r, i, 4));
        csrf_field();
        out("<input type=\"hidden\" name=\"id\" value=\"%s\"><button class=\"link\">Delete</button></form></td></tr>",
            cell(r, i, 0));
    }
    out("</tbody></table></div>");
    page_end();
}

/* "1299", "1299.5" or "1299.50" rupees -> paise */
static bool parse_price(const char *s, long long *paise)
{
    long long rupees = 0, part = 0;
    size_t whole = strspn(s, "0123456789");
    const char *dot = s + whole;
    if (whole == 0 || whole > 8 || !parse_int(format("%.*s", (int)whole, s), 0, 99999999, &rupees))
        return false;
    if (*dot == '.') {
        size_t decimals = strspn(dot + 1, "0123456789");
        if (decimals < 1 || decimals > 2 || dot[1 + decimals] || !parse_int(dot + 1, 0, 99, &part))
            return false;
        if (decimals == 1)
            part *= 10;
    } else if (*dot) {
        return false;
    }
    *paise = rupees * 100 + part;
    return *paise > 0;
}

static const char *save_product(long long id, const char *name, const char *category, const char *description)
{
    long long price, stock, low;
    if (!*name || strlen(name) > 120 || !*category || strlen(category) > 60 || strlen(description) > 500)
        return "Fill in the name and category. One of the texts may also be too long.";
    if (!parse_price(form_trim("price"), &price))
        return "Enter a price such as 499 or 499.50.";
    if (!parse_int(form_trim("stock"), id ? -1000000 : 0, 1000000, &stock))
        return "Enter the stock as a whole number.";
    if (!parse_int(form_trim("low_stock"), 0, 1000000, &low))
        return "Enter the low-stock level as a whole number.";
    if (!id) {
        db_exec(db, "INSERT INTO products (name, category, description, price, stock, low_stock) VALUES (?, ?, ?, ?, ?, ?)",
                "sssiii", name, category, description, price, stock, low);
        id = db_last_id();
    /* Stock is changed by an amount, not overwritten, so a sale made while the
     * admin has this form open isn't lost. */
    } else if (db_exec(db, "UPDATE products SET name = ?, category = ?, description = ?, price = ?, low_stock = ?, "
                           "stock = stock + ? WHERE id = ? AND active = 1 AND stock + ? BETWEEN 0 AND 1000000",
                       "sssiiiii", name, category, description, price, low, stock, id, stock) != 1) {
        return "That would take the stock below zero or above 1,000,000.";
    }
    activity("admin #%lld saved product #%lld (stock change %+lld)", me.id, id, stock);
    redirect("/admin/products?msg=saved");
}

void admin_product(void)
{
    const char *name = form_trim("name"), *category = form_trim("category"), *description = form_trim("description");
    const char *price = form("price"), *stock = form("stock"), *low = form("low_stock"), *error = NULL;
    const char *current = "";
    long long id = 0;
    if (*query("id")) {
        Result *r = NULL;
        if (parse_int(query("id"), 1, 1LL << 60, &id))
            r = db_query(db, "SELECT name, category, description, price, stock, low_stock FROM products "
                             "WHERE id = ? AND active = 1", "i", id);
        if (!r || !r->rows)
            page_error(404, "Product not found", "It may have been deleted.");
        current = cell(r, 0, 4);
        if (!is_post) {
            long long paise = cell_int(r, 0, 3);
            name = cell(r, 0, 0);
            category = cell(r, 0, 1);
            description = cell(r, 0, 2);
            price = format("%lld.%02lld", paise / 100, paise % 100);
            low = cell(r, 0, 5);
        }
    }
    if (is_post) {
        require_csrf();
        error = save_product(id, name, category, description);
    }
    page_start(id ? "Edit product" : "Add a product");
    page_alert(error);
    out("<form class=\"card narrow\" method=\"post\" action=\"/admin/product%s\">", id ? format("?id=%lld", id) : "");
    csrf_field();
    out("<label>Name<input name=\"name\" value=\"%s\" maxlength=\"120\" required></label>"
        "<label>Category<input name=\"category\" value=\"%s\" maxlength=\"60\" required></label>"
        "<label>Description<textarea name=\"description\" rows=\"3\" maxlength=\"500\">%s</textarea></label>"
        "<label>Price (&#8377;)<input name=\"price\" value=\"%s\" inputmode=\"decimal\" required></label>",
        esc(name), esc(category), esc(description), esc(price));
    if (id)
        out("<label>Add or remove stock (now %s; use -5 to remove 5)", current);
    else
        out("<label>Stock");
    out("<input type=\"number\" name=\"stock\" value=\"%s\" required></label>"
        "<label>Warn when stock reaches<input type=\"number\" name=\"low_stock\" value=\"%s\" min=\"0\" required></label>"
        "<button>Save</button></form>", *stock ? esc(stock) : "0", *low ? esc(low) : "5");
    page_end();
}

void admin_product_delete(void)
{
    long long id;
    require_csrf();
    if (parse_int(form("id"), 1, 1LL << 60, &id) &&
        db_exec(db, "UPDATE products SET active = 0 WHERE id = ? AND active = 1", "i", id) == 1)
        activity("admin #%lld deleted product #%lld", me.id, id);
    redirect("/admin/products?msg=deleted");
}

void admin_orders(void)
{
    static const char *statuses[] = { "PLACED", "CONFIRMED", "SHIPPED", "DELIVERED", "CANCELLED" };
    const char *status = query("status");
    Result *r = db_query(db,
        "SELECT o.id, o.created_at, u.name, o.status, o.total FROM orders o JOIN users u ON u.id = o.user_id "
        "WHERE ? = '' OR o.status = ? ORDER BY o.id DESC LIMIT 200", "ss", status, status);
    page_start("Orders");
    out("<form class=\"filters\" method=\"get\" action=\"/admin/orders\"><select name=\"status\" aria-label=\"Status\">"
        "<option value=\"\">All orders</option>");
    for (size_t i = 0; i < sizeof statuses / sizeof *statuses; i++)
        out("<option%s>%s</option>", strcmp(statuses[i], status) == 0 ? " selected" : "", statuses[i]);
    out("</select><button>Filter</button></form>");
    if (!r->rows) {
        out("<p>No orders here.</p>");
        page_end();
    }
    out("<div class=\"scroll\"><table><thead><tr><th>Order</th><th>Placed</th><th>Customer</th><th>Status</th>"
        "<th class=\"num\">Total</th></tr></thead><tbody>");
    for (int i = 0; i < r->rows; i++)
        out("<tr><td><a href=\"/order?id=%s\">#%s</a></td><td>%s</td><td>%s</td><td>%s</td><td class=\"num\">%s</td></tr>",
            cell(r, i, 0), cell(r, i, 0), cell(r, i, 1), esc(cell(r, i, 2)), badge(cell(r, i, 3)),
            money(cell_int(r, i, 4)));
    out("</tbody></table></div>");
    page_end();
}

void admin_order_status(void)
{
    long long id;
    const char *to = form("status"), *from, *note;
    require_csrf();
    if (!parse_int(form("id"), 1, 1LL << 60, &id))
        page_error(400, "Bad request", "That order number isn't valid.");
    if (strcmp(to, "SHIPPED") == 0) {
        from = "CONFIRMED";
        note = "Handed to the courier";
    } else if (strcmp(to, "DELIVERED") == 0) {
        from = "SHIPPED";
        note = "Delivered to the customer";
    } else if (strcmp(to, "CANCELLED") == 0) {
        from = "CONFIRMED";
        note = "Cancelled by the store and refunded";
    } else {
        page_error(400, "Bad request", "That status can't be set.");
    }

    const char *back = format("/order?id=%lld", id);
    db_command(db, "START TRANSACTION");
    Result *o = db_query(db, "SELECT status FROM orders WHERE id = ? FOR UPDATE", "i", id);
    if (!o->rows || strcmp(cell(o, 0, 0), from) != 0) {
        db_command(db, "ROLLBACK");
        redirect(format("%s&msg=nochange", back));
    }
    if (strcmp(to, "CANCELLED") == 0) {
        order_cancel(db, id, "REFUNDED", note);
    } else {
        db_exec(db, "UPDATE orders SET status = ? WHERE id = ?", "si", to, id);
        order_event(db, id, to, note);
    }
    db_command(db, "COMMIT");
    activity("admin #%lld changed order #%lld to %s", me.id, id, to);
    redirect(format("%s&msg=status", back));
}

void admin_customers(void)
{
    Result *r = db_query(db,
        "SELECT u.name, u.email, DATE(u.created_at), COUNT(o.id), "
        "COALESCE(SUM(CASE WHEN p.status = 'PAID' THEN p.amount END), 0) FROM users u "
        "LEFT JOIN orders o ON o.user_id = u.id LEFT JOIN payments p ON p.order_id = o.id "
        "WHERE u.role = 'customer' GROUP BY u.id ORDER BY u.name", "");
    page_start("Customers");
    if (!r->rows) {
        out("<p>No customers have signed up yet.</p>");
        page_end();
    }
    out("<div class=\"scroll\"><table><thead><tr><th>Name</th><th>Email</th><th>Joined</th><th class=\"num\">Orders</th>"
        "<th class=\"num\">Spent</th></tr></thead><tbody>");
    for (int i = 0; i < r->rows; i++)
        out("<tr><td>%s</td><td>%s</td><td>%s</td><td class=\"num\">%s</td><td class=\"num\">%s</td></tr>",
            esc(cell(r, i, 0)), esc(cell(r, i, 1)), cell(r, i, 2), cell(r, i, 3), money(cell_int(r, i, 4)));
    out("</tbody></table></div>");
    page_end();
}

void admin_activity(void)
{
    page_start("Activity");
    out("<p>The latest entries written by the website and the order processor.</p><pre class=\"card\">%s</pre>",
        esc(activity_tail(8000)));
    page_end();
}
