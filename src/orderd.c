/* orderd: the background order processor.
 *
 *   store.cgi --(Unix datagram socket)--> orderd --fork()--> one worker per order
 *
 * One epoll loop waits on three file descriptors:
 *   socket    a new order was placed
 *   signalfd  SIGCHLD (a worker ended) or SIGTERM/SIGINT (stop cleanly)
 *   timerfd   every 10 seconds, look for orders whose message was missed
 *
 * Messages only wake the daemon up. The database says what needs doing, so
 * nothing is lost if orderd or a worker stops halfway. */
#include "common.h"

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/epoll.h>
#include <sys/signalfd.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/timerfd.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

#define MAX_WORKERS     4
#define SWEEP_SECONDS   10
#define GATEWAY_SECONDS 2
#define WORKER_TIMEOUT  30

static struct { pid_t pid; long long order_id; } workers[MAX_WORKERS];
static int running;
static sigset_t handled, original;

static void die(const char *what)
{
    perror(what);
    exit(1);
}

/* Runs in the parent, which must survive a database outage. */
static void log_database_error(const char *message) { fprintf(stderr, "orderd: database error: %s\n", message); }

static void exit_on_database_error(const char *message)
{
    log_database_error(message);
    _exit(1);
}

/* Stands in for a real payment provider: slow, and declines one test card. */
static bool gateway_approves(const char *last4)
{
    sleep(GATEWAY_SECONDS);
    return strcmp(last4, "0002") != 0;
}

/* Runs in the child process. */
static void process_order(long long id)
{
    MYSQL *db = db_connect();
    Result *p = db_query(db, "SELECT card_last4 FROM payments WHERE order_id = ?", "i", id);
    if (!p->rows)
        return;
    bool approved = gateway_approves(cell(p, 0, 0));

    db_command(db, "START TRANSACTION");
    Result *o = db_query(db, "SELECT status FROM orders WHERE id = ? FOR UPDATE", "i", id);
    if (strcmp(cell(o, 0, 0), "PLACED") != 0) {     /* already handled */
        db_command(db, "ROLLBACK");
        return;
    }
    if (approved) {
        db_exec(db, "UPDATE payments SET status = 'PAID' WHERE order_id = ?", "i", id);
        db_exec(db, "UPDATE orders SET status = 'CONFIRMED' WHERE id = ?", "i", id);
        order_event(db, id, "CONFIRMED", "Payment approved");
    } else {
        order_cancel(db, id, "DECLINED", "Payment declined, items returned to stock");
    }
    db_command(db, "COMMIT");
    activity("order #%lld: payment %s", id, approved ? "approved" : "declined, stock restored");

    Result *low = db_query(db,
        "SELECT p.name, p.stock FROM products p JOIN order_items i ON i.product_id = p.id "
        "WHERE i.order_id = ? AND p.stock <= p.low_stock", "i", id);
    for (int i = 0; approved && i < low->rows; i++)
        activity("low stock: %s (%s left)", cell(low, i, 0), cell(low, i, 1));
    mysql_close(db);
}

static bool in_progress(long long order_id)
{
    for (int i = 0; i < MAX_WORKERS; i++)
        if (workers[i].pid && workers[i].order_id == order_id)
            return true;
    return false;
}

static void start_worker(long long order_id)
{
    int slot = 0;
    while (workers[slot].pid)
        slot++;
    pid_t pid = fork();
    if (pid < 0) {
        perror("orderd: fork");             /* the next sweep tries again */
        return;
    }
    if (pid == 0) {
        sigprocmask(SIG_SETMASK, &original, NULL);
        alarm(WORKER_TIMEOUT);              /* SIGALRM ends a stuck worker */
        db_on_error = exit_on_database_error;
        process_order(order_id);
        _exit(0);
    }
    workers[slot].pid = pid;
    workers[slot].order_id = order_id;
    running++;
}

/* Starts workers for waiting orders, oldest first, up to MAX_WORKERS. */
static void sweep(void)
{
    if (running == MAX_WORKERS)
        return;                             /* runs again when a worker ends */
    /* Connect each time: a connection held open would be copied into every
     * forked child, and two processes must not share one. */
    MYSQL *db = db_connect();
    if (!db)
        return;
    Result *r = db_query(db, "SELECT id FROM orders WHERE status = 'PLACED' ORDER BY id LIMIT 20", "");
    mysql_close(db);
    for (int i = 0; r && i < r->rows && running < MAX_WORKERS; i++)
        if (!in_progress(cell_int(r, i, 0)))
            start_worker(cell_int(r, i, 0));
    result_free(r);
}

/* Returns true if every worker that ended did its job. */
static bool reap_workers(void)
{
    int status;
    pid_t pid;
    bool ok = true;
    while ((pid = waitpid(-1, &status, WNOHANG)) > 0) {
        for (int i = 0; i < MAX_WORKERS; i++) {
            if (workers[i].pid != pid)
                continue;
            if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
                activity("order #%lld: worker failed, will retry", workers[i].order_id);
                ok = false;
            }
            workers[i].pid = 0;
            running--;
        }
    }
    return ok;
}

static int open_socket(void)
{
    struct sockaddr_un addr = { .sun_family = AF_UNIX, .sun_path = SOCKET_PATH };
    int fd = socket(AF_UNIX, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd < 0)
        die("socket");
    unlink(SOCKET_PATH);                    /* left over from an unclean stop */
    umask(0117);                            /* only our own user can connect */
    if (bind(fd, (struct sockaddr *)&addr, sizeof addr) < 0)
        die("bind " SOCKET_PATH);
    umask(0027);
    return fd;
}

static void watch(int epoll, int fd)
{
    struct epoll_event ev = { .events = EPOLLIN, .data.fd = fd };
    if (fd < 0 || epoll_ctl(epoll, EPOLL_CTL_ADD, fd, &ev) < 0)
        die("epoll");
}

int main(void)
{
    db_on_error = log_database_error;
    setvbuf(stdout, NULL, _IOLBF, 0);

    /* Block these signals so they are delivered through signalfd instead. */
    sigemptyset(&handled);
    sigaddset(&handled, SIGCHLD);
    sigaddset(&handled, SIGTERM);
    sigaddset(&handled, SIGINT);
    sigprocmask(SIG_BLOCK, &handled, &original);

    int sock = open_socket();
    int sigs = signalfd(-1, &handled, SFD_NONBLOCK | SFD_CLOEXEC);
    int timer = timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC);
    struct itimerspec every = { .it_interval.tv_sec = SWEEP_SECONDS, .it_value.tv_nsec = 1 };
    int epoll = epoll_create1(EPOLL_CLOEXEC);
    if (timer < 0 || epoll < 0 || timerfd_settime(timer, 0, &every, NULL) < 0)
        die("setup");
    watch(epoll, sock);
    watch(epoll, sigs);
    watch(epoll, timer);
    activity("orderd started");

    bool stopping = false;
    while (!stopping || running > 0) {
        struct epoll_event ev;
        if (epoll_wait(epoll, &ev, 1, -1) < 0)
            continue;                       /* interrupted */

        bool look = false;
        if (ev.data.fd == sock) {
            char message[32];
            while (recv(sock, message, sizeof message, 0) >= 0)
                look = true;
        } else if (ev.data.fd == timer) {
            uint64_t ticks;
            look = read(timer, &ticks, sizeof ticks) > 0;
        } else {
            struct signalfd_siginfo si;
            while (read(sigs, &si, sizeof si) == sizeof si) {
                if (si.ssi_signo == SIGCHLD)
                    look = reap_workers();  /* after a failure, wait for the timer */
                else
                    stopping = true;        /* let running workers finish first */
            }
        }
        if (look && !stopping)
            sweep();
    }
    unlink(SOCKET_PATH);
    activity("orderd stopped");
    return 0;
}
