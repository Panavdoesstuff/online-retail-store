/* Logins. The browser holds a random token; the database holds only its hash. */
#include "web.h"

#include <string.h>

#define COOKIE "session"
#define SESSION_HOURS 12

struct user me;

void session_load(void)
{
    const char *token = cookie(COOKIE);
    if (strlen(token) != 64)
        return;
    Result *r = db_query(db,
        "SELECT u.id, u.name, u.role, s.csrf FROM sessions s JOIN users u ON u.id = s.user_id "
        "WHERE s.token_hash = SHA2(?, 256) AND s.expires_at > NOW()", "s", token);
    if (r->rows) {
        me.id = cell_int(r, 0, 0);
        me.name = cell(r, 0, 1);
        me.admin = strcmp(cell(r, 0, 2), "admin") == 0;
        me.csrf = cell(r, 0, 3);
    }
}

void session_start(long long user_id)
{
    char token[65], csrf[65];
    session_end();                          /* never reuse an old session */
    random_hex(token, 32);
    random_hex(csrf, 32);
    db_exec(db, "DELETE FROM sessions WHERE expires_at < NOW()", "");
    db_exec(db, "INSERT INTO sessions (token_hash, user_id, csrf, expires_at) "
                "VALUES (SHA2(?, 256), ?, ?, NOW() + INTERVAL ? HOUR)", "sisi",
            token, user_id, csrf, (long long)SESSION_HOURS);
    set_cookie(COOKIE, token, SESSION_HOURS * 3600L);
}

void session_end(void)
{
    db_exec(db, "DELETE FROM sessions WHERE token_hash = SHA2(?, 256)", "s", cookie(COOKIE));
}

void require_login(void)
{
    if (!me.id)
        redirect("/login?msg=login");
}

void require_admin(void)
{
    require_login();
    if (!me.admin)
        page_error(403, "Admins only", "Your account can't open this page.");
}

/* Every form carries a secret that other websites can't read, so they can't
 * submit forms here on a logged-in user's behalf. */
void require_csrf(void)
{
    if (!is_post)
        page_error(405, "Not allowed", "Please use the buttons on the page.");
    require_login();
    if (strcmp(form("csrf"), me.csrf) != 0)
        page_error(403, "Form expired", "Go back, reload the page and try again.");
}
