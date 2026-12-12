/* What customers use: products, cart, checkout and order tracking. */
#include "web.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#define CARD_OK      "4242424242424242"
#define CARD_DECLINE "4000000000000002"

void shop_page(void)
{
    const char *search = query("q"), *category = query("category");
    Result *cats = db_query(db, "SELECT DISTINCT category FROM products WHERE active = 1 ORDER BY category", "");
    Result *r = db_query(db,
        "SELECT id, name, category, description, price, stock, low_stock FROM products "
        "WHERE active = 1 AND (? = '' OR category = ?) "
        "AND (INSTR(name, ?) > 0 OR INSTR(description, ?) > 0) ORDER BY name",
        "ssss", category, category, search, search);

    page_start("Shop");
    out("<form class=\"filters\" method=\"get\" action=\"/\">"
        "<input type=\"search\" name=\"q\" value=\"%s\" placeholder=\"Search products\" aria-label=\"Search products\">"
        "<select name=\"category\" aria-label=\"Category\"><option value=\"\">All categories</option>", esc(search));
    for (int i = 0; i < cats->rows; i++) {
        const char *c = cell(cats, i, 0);
        out("<option%s>%s</option>", strcmp(c, category) == 0 ? " selected" : "", esc(c));
    }
    out("</select><button>Search</button></form>");
    if (!r->rows)
        out("<p>No products match. <a href=\"/\">Show everything</a></p>");

    out("<div class=\"grid\">");
    for (int i = 0; i < r->rows; i++) {
        long long stock = cell_int(r, i, 5);
        out("<article class=\"card product\"><small>%s</small><h2>%s</h2><p>%s</p><strong>%s</strong>",
            esc(cell(r, i, 2)), esc(cell(r, i, 1)), esc(cell(r, i, 3)), money(cell_int(r, i, 4)));
        if (stock == 0)
            out("<span class=\"stock out\">Out of stock</span>");
        else if (stock <= cell_int(r, i, 6))
            out("<span class=\"stock low\">Only %lld left</span>", stock);
        else
            out("<span class=\"stock\">In stock</span>");
        if (stock > 0 && !me.admin) {
            if (me.id) {
                out("<form class=\"row\" method=\"post\" action=\"/cart/add\">");
                csrf_field();
                out("<input type=\"hidden\" name=\"id\" value=\"%s\">"
                    "<input type=\"number\" name=\"quantity\" value=\"1\" min=\"1\" max=\"%lld\" aria-label=\"Quantity\">"
                    "<button>Add to cart</button></form>", cell(r, i, 0), stock);
            } else {
                out("<a class=\"button\" href=\"/login?msg=login\">Log in to buy</a>");
            }
        }
        out("</article>");
    }
    out("</div>");
    page_end();
}

static void require_customer(void)
{
    require_login();
    if (me.admin)
        page_error(403, "Customers only", "Use a customer account to shop.");
}

void cart_add(void)
{
    long long id, quantity;
    require_csrf();
    require_customer();
    if (!parse_int(form("id"), 1, 1LL << 60, &id) || !parse_int(form("quantity"), 1, 1000, &quantity))
        page_error(400, "Bad request", "Choose a quantity of at least 1.");
    /* Inserts nothing unless stock covers what is already in the cart plus this. */
    long long done = db_exec(db,
        "INSERT INTO cart_items (user_id, product_id, quantity) "
        "SELECT ?, p.id, ? FROM products p LEFT JOIN cart_items c ON c.product_id = p.id AND c.user_id = ? "
        "WHERE p.id = ? AND p.active = 1 AND p.stock >= ? + COALESCE(c.quantity, 0) "
        "ON DUPLICATE KEY UPDATE quantity = cart_items.quantity + ?",
        "iiiiii", me.id, quantity, me.id, id, quantity, quantity);
    redirect(done > 0 ? "/cart?msg=added" : "/?msg=stock");
}

void cart_update(void)
{
    long long id, quantity;
    require_csrf();
    require_customer();
    if (!parse_int(form("id"), 1, 1LL << 60, &id) || !parse_int(form("quantity"), 0, 1000, &quantity))
        page_error(400, "Bad request", "That quantity isn't valid.");
    if (quantity == 0) {
        db_exec(db, "DELETE FROM cart_items WHERE user_id = ? AND product_id = ?", "ii", me.id, id);
        redirect("/cart?msg=cart");
    }
    long long done = db_exec(db,
        "UPDATE cart_items c JOIN products p ON p.id = c.product_id SET c.quantity = ? "
        "WHERE c.user_id = ? AND c.product_id = ? AND p.stock >= ?", "iiii", quantity, me.id, id, quantity);
    redirect(done > 0 ? "/cart?msg=cart" : "/cart?msg=stock");
}

/* id, name, price, quantity, stock; products deleted since are left out */
static Result *load_cart(long long *total)
{
    Result *r = db_query(db,
        "SELECT p.id, p.name, p.price, c.quantity, p.stock FROM cart_items c "
        "JOIN products p ON p.id = c.product_id WHERE c.user_id = ? AND p.active = 1 ORDER BY p.id", "i", me.id);
    *total = 0;
    for (int i = 0; i < r->rows; i++)
        *total += cell_int(r, i, 2) * cell_int(r, i, 3);
    return r;
}

void cart_page(void)
{
    long long total;
    require_customer();
    Result *r = load_cart(&total);
    page_start("Your cart");
    if (!r->rows) {
        out("<p>Your cart is empty. <a href=\"/\">Browse products</a></p>");
        page_end();
    }
    out("<div class=\"scroll\"><table><thead><tr><th>Product</th><th>Price</th><th>Quantity</th>"
        "<th class=\"num\">Subtotal</th><th></th></tr></thead><tbody>");
    for (int i = 0; i < r->rows; i++) {
        long long price = cell_int(r, i, 2), quantity = cell_int(r, i, 3), stock = cell_int(r, i, 4);
        out("<tr><td>%s", esc(cell(r, i, 1)));
        if (stock < quantity)
            out("<br><span class=\"stock out\">Only %lld left</span>", stock);
        out("</td><td>%s</td><td><form class=\"row\" method=\"post\" action=\"/cart/update\">", money(price));
        csrf_field();
        out("<input type=\"hidden\" name=\"id\" value=\"%s\"><input type=\"number\" name=\"quantity\" value=\"%lld\" "
            "min=\"0\" max=\"1000\" aria-label=\"Quantity\"><button class=\"secondary\">Update</button></form></td>"
            "<td class=\"num\">%s</td><td><form method=\"post\" action=\"/cart/update\">",
            cell(r, i, 0), quantity, money(price * quantity));
        csrf_field();
        out("<input type=\"hidden\" name=\"id\" value=\"%s\"><input type=\"hidden\" name=\"quantity\" value=\"0\">"
            "<button class=\"link\">Remove</button></form></td></tr>", cell(r, i, 0));
    }
    out("</tbody><tfoot><tr><th colspan=\"3\">Total</th><th class=\"num\">%s</th><th></th></tr></tfoot></table></div>"
        "<a class=\"button\" href=\"/checkout\">Go to checkout</a>", money(total));
    page_end();
}

/* Tells orderd about a new order through its Unix socket. If orderd is down the
 * order is still safe: orderd also checks the database for waiting orders. */
static void notify_orderd(long long order_id)
{
    struct sockaddr_un addr = { .sun_family = AF_UNIX, .sun_path = SOCKET_PATH };
    char *message = format("%lld", order_id);
    int fd = socket(AF_UNIX, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd < 0 || sendto(fd, message, strlen(message), 0, (struct sockaddr *)&addr, sizeof addr) < 0)
        fprintf(stderr, "store.cgi: orderd not notified: %s\n", strerror(errno));
    if (fd >= 0)
        close(fd);
}

/* Stock, order, payment and cart change together or not at all. */
static const char *place_order(const char *name, const char *phone, const char *address, const char *card)
{
    long long shown_total, total;
    if (!*name || strlen(name) > 80)
        return "Enter the name for delivery (up to 80 characters).";
    if (strlen(phone) < 7 || strlen(phone) > 20 || strspn(phone, "0123456789+- ") != strlen(phone))
        return "Enter a valid phone number.";
    if (strlen(address) < 10 || strlen(address) > 300)
        return "Enter the full delivery address (10 to 300 characters).";

    char digits[17];
    size_t n = 0;
    for (const char *c = card; *c; c++)
        if (*c != ' ' && n < sizeof digits)
            digits[n++] = *c;
    if (n != 16 || (memcmp(digits, CARD_OK, 16) != 0 && memcmp(digits, CARD_DECLINE, 16) != 0))
        return "Payments are simulated. Use one of the test cards shown below, never a real card.";

    db_command(db, "START TRANSACTION");
    /* Locking the cart makes a double-click wait, then find the cart empty. */
    db_query(db, "SELECT product_id FROM cart_items WHERE user_id = ? FOR UPDATE", "i", me.id);
    Result *items = load_cart(&total);
    if (!items->rows) {
        db_command(db, "ROLLBACK");
        redirect("/orders");
    }
    if (!parse_int(form("total"), 0, 1LL << 60, &shown_total) || shown_total != total) {
        db_command(db, "ROLLBACK");
        return "Your cart or a price changed. Check the new total and try again.";
    }

    db_exec(db, "INSERT INTO orders (user_id, total, ship_name, ship_phone, ship_addr) VALUES (?, ?, ?, ?, ?)",
            "iisss", me.id, total, name, phone, address);
    long long order_id = db_last_id();
    for (int i = 0; i < items->rows; i++) {
        long long id = cell_int(items, i, 0), price = cell_int(items, i, 2), quantity = cell_int(items, i, 3);
        /* The WHERE clause is what stops two customers buying the last item. */
        if (db_exec(db, "UPDATE products SET stock = stock - ? WHERE id = ? AND active = 1 AND price = ? AND stock >= ?",
                    "iiii", quantity, id, price, quantity) != 1) {
            db_command(db, "ROLLBACK");
            return format("%s is no longer available in that quantity. Please update your cart.", cell(items, i, 1));
        }
        db_exec(db, "INSERT INTO order_items (order_id, product_id, name, price, quantity) VALUES (?, ?, ?, ?, ?)",
                "iisii", order_id, id, cell(items, i, 1), price, quantity);
    }
    db_exec(db, "INSERT INTO payments (order_id, amount, card_last4) VALUES (?, ?, ?)", "iis",
            order_id, total, format("%.4s", digits + 12));
    order_event(db, order_id, "PLACED", "Order received, waiting for payment");
    db_exec(db, "DELETE FROM cart_items WHERE user_id = ?", "i", me.id);
    db_command(db, "COMMIT");

    activity("order #%lld placed by customer #%lld", order_id, me.id);
    notify_orderd(order_id);
    redirect(format("/order?id=%lld", order_id));
}

void checkout_page(void)
{
    const char *error = NULL, *name = form_trim("name"), *phone = form_trim("phone"), *address = form_trim("address");
    long long total;
    require_customer();
    if (is_post) {
        require_csrf();
        error = place_order(name, phone, address, form("card"));
    }
    Result *r = load_cart(&total);
    if (!r->rows)
        redirect("/cart");
    page_start("Checkout");
    page_alert(error);
    out("<div class=\"split\"><form class=\"card\" method=\"post\" action=\"/checkout\">");
    csrf_field();
    out("<input type=\"hidden\" name=\"total\" value=\"%lld\"><h2>Delivery</h2>"
        "<label>Name<input name=\"name\" value=\"%s\" maxlength=\"80\" required></label>"
        "<label>Phone<input name=\"phone\" value=\"%s\" maxlength=\"20\" inputmode=\"tel\" required></label>"
        "<label>Address<textarea name=\"address\" rows=\"3\" maxlength=\"300\" required>%s</textarea></label>"
        "<h2>Payment</h2><p class=\"notice\">This is a simulated payment. No money moves. Don't type a real card number.</p>"
        "<label>Test card number<input name=\"card\" value=\"4242 4242 4242 4242\" inputmode=\"numeric\" "
        "autocomplete=\"off\" required></label><p><small>4242 4242 4242 4242 is approved. 4000 0000 0000 0002 is declined."
        "</small></p><button>Pay %s</button></form><aside class=\"card\"><h2>Your order</h2><ul class=\"plain\">",
        total, esc(*name ? name : me.name), esc(phone), esc(address), money(total));
    for (int i = 0; i < r->rows; i++)
        out("<li><span>%s &times; %s</span><span>%s</span></li>", esc(cell(r, i, 1)), cell(r, i, 3),
            money(cell_int(r, i, 2) * cell_int(r, i, 3)));
    out("<li class=\"total\"><span>Total</span><span>%s</span></li></ul></aside></div>", money(total));
    page_end();
}

void orders_page(void)
{
    require_customer();
    Result *r = db_query(db, "SELECT id, created_at, status, total FROM orders WHERE user_id = ? ORDER BY id DESC",
                         "i", me.id);
    page_start("My orders");
    if (!r->rows) {
        out("<p>You have no orders yet. <a href=\"/\">Browse products</a></p>");
        page_end();
    }
    out("<div class=\"scroll\"><table><thead><tr><th>Order</th><th>Placed</th><th>Status</th><th class=\"num\">Total</th>"
        "</tr></thead><tbody>");
    for (int i = 0; i < r->rows; i++)
        out("<tr><td><a href=\"/order?id=%s\">#%s</a></td><td>%s</td><td>%s</td><td class=\"num\">%s</td></tr>",
            cell(r, i, 0), cell(r, i, 0), cell(r, i, 1), badge(cell(r, i, 2)), money(cell_int(r, i, 3)));
    out("</tbody></table></div>");
    page_end();
}

static void status_button(const char *order_id, const char *status, const char *label, const char *cls)
{
    out("<form method=\"post\" action=\"/admin/order/status\">");
    csrf_field();
    out("<input type=\"hidden\" name=\"id\" value=\"%s\"><input type=\"hidden\" name=\"status\" value=\"%s\">"
        "<button class=\"%s\">%s</button></form>", order_id, status, cls, label);
}

void order_page(void)
{
    long long id;
    require_login();
    if (!parse_int(query("id"), 1, 1LL << 60, &id))
        page_error(404, "Order not found", "There is no such order.");
    /* Customers can only open their own orders; admins can open any. */
    Result *o = db_query(db,
        "SELECT o.id, o.status, o.total, o.ship_name, o.ship_phone, o.ship_addr, p.status, p.card_last4 "
        "FROM orders o JOIN payments p ON p.order_id = o.id WHERE o.id = ? AND (o.user_id = ? OR ?)",
        "iii", id, me.id, (long long)me.admin);
    if (!o->rows)
        page_error(404, "Order not found", "There is no such order.");
    Result *items = db_query(db, "SELECT name, price, quantity FROM order_items WHERE order_id = ?", "i", id);
    Result *events = db_query(db, "SELECT status, note, created_at FROM order_events WHERE order_id = ? ORDER BY id", "i", id);
    const char *status = cell(o, 0, 1);

    page_start(format("Order #%lld", id));
    out("<p>%s</p>", badge(status));
    if (strcmp(status, "PLACED") == 0)
        out("<p class=\"notice\">Your payment is being processed. <a href=\"/order?id=%lld\">Refresh</a></p>", id);
    if (me.admin) {
        out("<div class=\"row\">");
        if (strcmp(status, "CONFIRMED") == 0) {
            status_button(cell(o, 0, 0), "SHIPPED", "Mark as shipped", "");
            status_button(cell(o, 0, 0), "CANCELLED", "Cancel and refund", "danger");
        } else if (strcmp(status, "SHIPPED") == 0) {
            status_button(cell(o, 0, 0), "DELIVERED", "Mark as delivered", "");
        }
        out("</div>");
    }
    out("<div class=\"split\"><section class=\"card\"><h2>Items</h2><ul class=\"plain\">");
    for (int i = 0; i < items->rows; i++)
        out("<li><span>%s &times; %s</span><span>%s</span></li>", esc(cell(items, i, 0)), cell(items, i, 2),
            money(cell_int(items, i, 1) * cell_int(items, i, 2)));
    out("<li class=\"total\"><span>Total</span><span>%s</span></li></ul>"
        "<h2>Payment</h2><p>Card ending %s %s</p><h2>Delivery</h2><p>%s<br>%s<br>%s</p></section>",
        money(cell_int(o, 0, 2)), cell(o, 0, 7), badge(cell(o, 0, 6)),
        esc(cell(o, 0, 3)), esc(cell(o, 0, 4)), esc(cell(o, 0, 5)));
    out("<section class=\"card\"><h2>Tracking</h2><ol class=\"timeline\">");
    for (int i = 0; i < events->rows; i++)
        out("<li>%s<br>%s<br><small>%s</small></li>", badge(cell(events, i, 0)), esc(cell(events, i, 1)),
            cell(events, i, 2));
    out("</ol></section></div>");
    page_end();
}
