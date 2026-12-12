/* Creates the admin account from ADMIN_EMAIL and ADMIN_PASSWORD if it is missing. */
#include "common.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(void)
{
    const char *email = getenv("ADMIN_EMAIL"), *password = getenv("ADMIN_PASSWORD");
    if (!email || !*email || !password || strlen(password) < 8) {
        fputs("mkadmin: set ADMIN_EMAIL and ADMIN_PASSWORD (8+ characters)\n", stderr);
        return 1;
    }
    MYSQL *db = db_connect();
    Result *r = db_query(db, "SELECT id FROM users WHERE email = ?", "s", email);
    if (r->rows == 0) {
        char *hash = password_hash(password);
        if (!hash)
            return 1;
        db_exec(db, "INSERT INTO users (name, email, password_hash, role) VALUES ('Admin', ?, ?, 'admin')",
                "ss", email, hash);
        puts("mkadmin: admin account created");
    }
    mysql_close(db);
    return 0;
}
