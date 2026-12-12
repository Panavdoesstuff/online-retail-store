# Design document

## 1. Purpose

The system runs a small online store. Customers find products, order, pay and track their orders. Admins manage
products and stock, ship orders and read sales reports. It is written in C and uses Linux system calls directly.

## 2. Requirements

| Required feature | How it is met | Main code |
|---|---|---|
| User-friendly interface | Web pages for phones and computers | `src/page.c`, `static/style.css` |
| Real-time inventory | Stock changes in the same transaction as the order | `place_order` in `src/shop.c` |
| Secure login for admins and customers | Hashed passwords, sessions, two roles | `src/account.c`, `src/session.c` |
| Add, modify and delete products | Admin product pages | `src/admin.c` |
| Online payment | Simulated payment that approves or declines | `gateway_approves` in `src/orderd.c` |
| Order processing and tracking | Background daemon and a status timeline | `src/orderd.c`, `order_events` table |
| Reports | Revenue, daily sales, best sellers, stock value | `admin_dashboard` in `src/admin.c` |

## 3. Architecture

```mermaid
flowchart LR
    B[Browser] -->|HTTP| A[Apache]
    A -->|CGI| S["store.cgi<br>one process per request"]
    S -->|SQL| M[(MySQL)]
    S -->|"Unix socket: order number"| O["orderd<br>background daemon"]
    O -->|"fork()"| W["Workers<br>one process per order"]
    W -->|payment result| M
```

| Program | Job | Runs |
|---|---|---|
| `store.cgi` | Builds every web page and handles every form | Once per request, started by Apache |
| `orderd` | Processes payments for new orders | All the time |
| `mkadmin` | Creates the admin account if it is missing | Once, each time the web container starts |

These run in three containers: `db` (MySQL), `web` (Apache and `store.cgi`) and `orderd`. The `web` and `orderd`
containers share two folders: one for the socket and one for the activity log.

### Why a separate daemon

A real payment can take several seconds. `store.cgi` saves the order and answers at once, and `orderd` does the slow
part. If `orderd` is down, customers can still order, and the orders are processed when it returns.

## 4. Life of an order

```mermaid
stateDiagram-v2
    [*] --> PLACED: customer checks out
    PLACED --> CONFIRMED: payment approved
    PLACED --> CANCELLED: payment declined
    CONFIRMED --> SHIPPED: admin ships it
    CONFIRMED --> CANCELLED: admin cancels and refunds
    SHIPPED --> DELIVERED: admin marks delivered
    DELIVERED --> [*]
    CANCELLED --> [*]
```

**Checkout** (`place_order` in `src/shop.c`) is one database transaction:

1. Lock the customer's cart, so a double-click can't order twice.
2. Check that the total still matches the one the customer saw.
3. Create the order and reduce the stock of each product.
4. Save the payment as pending, add the first tracking entry and empty the cart.
5. Commit, then send the order number to `orderd`.

If any step fails, the whole transaction is rolled back and nothing changes.

**Payment** (`process_order` in `src/orderd.c`) runs in a worker process. It waits 2 seconds to imitate a payment
provider, locks the order, checks that it is still `PLACED`, then confirms it or cancels it and returns the stock.

## 5. Linux systems programming

### orderd

`orderd` has one loop that sleeps in `epoll_wait` until one of three file descriptors is ready:

| File descriptor | Wakes up when | Action |
|---|---|---|
| Unix datagram socket | `store.cgi` sends an order number | Look for waiting orders |
| `signalfd` | A worker ends (`SIGCHLD`), or the daemon is told to stop (`SIGTERM`, `SIGINT`) | Collect the worker with `waitpid`, or finish running workers and exit |
| `timerfd` | Every 10 seconds | Look for orders whose message was missed |

- Up to 4 workers run at once. Other orders wait in the database.
- The message only wakes the daemon up. The database says which orders are waiting, so a lost message can't lose an order.
- Each worker opens its own MySQL connection, because two processes must not share one.
- `alarm(30)` ends a worker that gets stuck. Its transaction rolls back and the order is tried again.

### Activity log

Website requests and workers are separate processes that write to the same file. `src/activity.c` takes an `fcntl`
write lock before adding a line, so lines never mix. The admin page that shows the log takes a read lock.

### CGI

Apache passes a request to `store.cgi` through environment variables and standard input. `src/http.c` reads the form
with `read()` in a loop, because one call may return only part of the data.

## 6. Database

```mermaid
erDiagram
    users ||--o{ sessions : "logs in"
    users ||--o{ cart_items : "fills"
    users ||--o{ orders : "places"
    products ||--o{ cart_items : "is in"
    products ||--o{ order_items : "is sold in"
    orders ||--|{ order_items : "contains"
    orders ||--|| payments : "is paid by"
    orders ||--|{ order_events : "is tracked by"
```

| Table | Holds |
|---|---|
| `users` | Name, email, password hash, role, failed logins |
| `sessions` | Hash of each login token, with its expiry time |
| `products` | Name, category, price, stock, low-stock level |
| `cart_items` | What each customer has in the cart |
| `orders` | Status, total and delivery details |
| `order_items` | Products in each order, with the name and price at that time |
| `payments` | Amount, status and the last 4 card digits |
| `order_events` | One row per status change |

Main decisions:

- **Money is stored as whole paise** in `BIGINT` columns, which avoids rounding errors.
- **Deleting a product hides it** (`active = 0`), because old orders still refer to it.
- **Stock can't go below zero.** A `CHECK` rule in the database backs up the checks in the code.

### Selling the last item once

```sql
UPDATE products SET stock = stock - ? WHERE id = ? AND active = 1 AND price = ? AND stock >= ?
```

The check and the change are one statement. MySQL locks the row, so when two customers buy the last item at once, the
second update matches no row and that order is rolled back. Products are always locked in order of `id`, so two
transactions can't block each other on the same products.

## 7. Security

| Risk | Protection |
|---|---|
| Stolen password table | Passwords are hashed with yescrypt, each with its own salt |
| Guessing passwords | 5 wrong passwords lock the account for 5 minutes |
| Stolen session table | Only a SHA-256 hash of each login token is stored. Sessions end after 12 hours |
| SQL injection | Every value is sent through a prepared statement |
| Script injection (XSS) | User text is escaped in `esc()`, and a Content-Security-Policy blocks scripts |
| Forged forms (CSRF) | Forms that change data while logged in carry a secret token |
| Opening someone else's order | The query only returns the customer's own orders |
| Customers opening admin pages | `main.c` checks the role before every `/admin` page |
| Real card numbers | Only the two test cards are accepted, and only the last 4 digits are stored |

## 8. Testing

`./tests/run.sh` starts a separate temporary store and runs 12 tests through its web pages. They cover the full order
flow, declined and refunded payments, 8 customers buying the last item at once, orders placed while `orderd` is
stopped, access control, forged forms, invalid input, account locking, logout and stock changes.

## 9. Limits

- Payments are simulated. No payment provider is connected.
- The store runs on one computer over HTTP. Putting it online needs HTTPS.
- There are no product photos, emails or password resets.
- Starting one process per request is simple, but slower than a long-running server when there are many visitors.
