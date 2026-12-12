# Online Retail Store Management System

An online store written in C for Linux, using Apache and MySQL.

- **Customers** sign up, search products, fill a cart, pay (simulated) and track their orders.
- **Admins** manage products and stock, ship or cancel orders, and see sales reports, customers and an activity log.

## Documents

- [Installation guide](docs/installation.md)
- [User manual](docs/user-manual.md)
- [Design document](docs/design.md)
- [Presentation slides](docs/slides.pdf)

## Install and run

You need Docker ([OrbStack](https://orbstack.dev) or Docker Desktop on a Mac, Docker Engine on Linux).
Everything else runs in Ubuntu containers.

```bash
./setup.sh
```

Open <http://localhost:8080>. The first run creates `.env` with random passwords. Log in as admin with the
`ADMIN_EMAIL` and `ADMIN_PASSWORD` from that file. `.env` is ignored by git, so never commit it.

| Task | Command |
|---|---|
| Stop the store (data is kept) | `docker compose down` |
| Start it, or rebuild after a code change | `./setup.sh` |
| See logs | `docker compose logs -f web orderd` |
| Run the tests (needs Python 3) | `./tests/run.sh` |
| Delete all data and start over | `docker compose down -v` |

`ADMIN_PASSWORD` is only read when the admin account is first created.

### Test cards

Payments are simulated and the checkout refuses any other number.

| Card | Result |
|---|---|
| `4242 4242 4242 4242` | Approved |
| `4000 0000 0000 0002` | Declined, and the items go back into stock |

## How it works

```
Browser --> Apache --> store.cgi (one process per request) --> MySQL
                           |                                     ^
                           | Unix socket: "order 12 is waiting"  |
                           v                                     |
                        orderd --fork()--> one worker per order -+
```

1. Checkout reduces the stock and saves the order in one database transaction.
2. `store.cgi` sends the order number to `orderd`, a background daemon.
3. `orderd` forks a worker, which runs the simulated payment and then confirms or cancels the order.
4. An admin marks the order as shipped, then delivered.

If `orderd` is stopped, orders wait in the database and are processed when it starts again.

### Linux systems programming used

| Topic | Where |
|---|---|
| Processes: `fork`, `waitpid`, `alarm` | `src/orderd.c` |
| Signals: `sigprocmask`, `signalfd`, clean stop on `SIGTERM` | `src/orderd.c` |
| Sockets: Unix datagram socket between the website and the daemon | `src/shop.c`, `src/orderd.c` |
| Waiting on many events: `epoll`, `timerfd` | `src/orderd.c` |
| File locking: `fcntl` locks on a log shared by many processes | `src/activity.c` |
| Low-level I/O: `open`, `read`, `pread`, `fstat`, `getrandom` | `src/http.c`, `src/activity.c`, `src/util.c` |

### Security

- Passwords are hashed with yescrypt. An account locks for 5 minutes after 5 wrong passwords.
- All SQL values go through prepared statements, and all text is escaped before it is put in a page.
- Every form that changes data while logged in carries a CSRF token.
- This is a class project that runs on your own computer over HTTP. Putting it online would need HTTPS.

## Files

| Path | What it is |
|---|---|
| `src/main.c` | Starts each request and picks the page |
| `src/http.c`, `src/page.c`, `src/session.c` | Reading requests, page layout, logins |
| `src/shop.c`, `src/account.c`, `src/admin.c` | The pages |
| `src/orderd.c` | Background order processor |
| `src/db.c`, `src/activity.c`, `src/password.c`, `src/util.c` | Shared code |
| `src/mkadmin.c` | Creates the admin account on first start |
| `db/` | Database tables and sample products |
| `docker/`, `Dockerfile`, `docker-compose.yml` | Linux, Apache and container setup |
| `tests/` | End-to-end tests |
| `docs/` | Design document, user manual and installation guide |
