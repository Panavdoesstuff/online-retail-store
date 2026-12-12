/* Sign up, log in, log out. */
#include "web.h"

#include <ctype.h>
#include <string.h>

#define MAX_FAILED_LOGINS 5

static bool valid_email(const char *s)
{
    const char *at = strchr(s, '@');
    if (!at || at == s || strchr(at + 1, '@') || !strchr(at + 1, '.') || strlen(s) > 190)
        return false;
    for (; *s; s++)
        if (isspace((unsigned char)*s) || iscntrl((unsigned char)*s))
            return false;
    return true;
}

static const char *try_login(const char *email, const char *password)
{
    static const char *wrong = "Wrong email or password.";
    Result *r = db_query(db,
        "SELECT id, password_hash, role, locked_until > NOW() FROM users WHERE email = ?", "s", email);
    if (!r->rows) {
        password_hash(password);            /* take as long as a real check would */
        return wrong;
    }
    long long id = cell_int(r, 0, 0);
    if (cell_int(r, 0, 3))
        return "Too many wrong passwords. Try again in 5 minutes.";
    if (!password_check(password, cell(r, 0, 1))) {
        db_exec(db, "UPDATE users SET failed_logins = failed_logins + 1 WHERE id = ?", "i", id);
        if (db_exec(db, "UPDATE users SET failed_logins = 0, locked_until = NOW() + INTERVAL 5 MINUTE "
                        "WHERE id = ? AND failed_logins >= ?", "ii", id, (long long)MAX_FAILED_LOGINS))
            activity("account #%lld locked after repeated wrong passwords", id);
        return wrong;
    }
    db_exec(db, "UPDATE users SET failed_logins = 0, locked_until = NULL WHERE id = ?", "i", id);
    session_start(id);
    redirect(strcmp(cell(r, 0, 2), "admin") == 0 ? "/admin" : "/");
}

void login_page(void)
{
    const char *email = form_trim("email"), *error = NULL;
    if (is_post)
        error = try_login(email, form("password"));
    page_start("Log in");
    page_alert(error);
    out("<form class=\"card narrow\" method=\"post\" action=\"/login\">"
        "<label>Email<input type=\"email\" name=\"email\" value=\"%s\" autocomplete=\"email\" required></label>"
        "<label>Password<input type=\"password\" name=\"password\" autocomplete=\"current-password\" required></label>"
        "<button>Log in</button><p>New here? <a href=\"/register\">Create an account</a></p></form>", esc(email));
    page_end();
}

static const char *try_register(const char *name, const char *email, const char *password)
{
    if (!*name || strlen(name) > 80)
        return "Enter your name (up to 80 characters).";
    if (!valid_email(email))
        return "Enter a valid email address.";
    if (strlen(password) < 8 || strlen(password) > 200)
        return "Use a password of at least 8 characters.";
    char *hash = password_hash(password);
    if (!hash)
        return "That password can't be used. Try another.";
    /* IGNORE + the UNIQUE email column: safe even if two people sign up at once */
    if (db_exec(db, "INSERT IGNORE INTO users (name, email, password_hash) VALUES (?, ?, ?)", "sss",
                name, email, hash) != 1)
        return "That email already has an account.";
    session_start(db_last_id());
    redirect("/?msg=welcome");
}

void register_page(void)
{
    const char *name = form_trim("name"), *email = form_trim("email"), *error = NULL;
    if (is_post)
        error = try_register(name, email, form("password"));
    page_start("Create an account");
    page_alert(error);
    out("<form class=\"card narrow\" method=\"post\" action=\"/register\">"
        "<label>Name<input name=\"name\" value=\"%s\" maxlength=\"80\" autocomplete=\"name\" required></label>"
        "<label>Email<input type=\"email\" name=\"email\" value=\"%s\" autocomplete=\"email\" required></label>"
        "<label>Password (8 or more characters)<input type=\"password\" name=\"password\" minlength=\"8\" "
        "autocomplete=\"new-password\" required></label><button>Create account</button></form>",
        esc(name), esc(email));
    page_end();
}

void logout(void)
{
    require_csrf();
    session_end();
    set_cookie("session", "", 0);
    redirect("/login?msg=bye");
}
