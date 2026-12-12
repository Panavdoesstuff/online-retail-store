#include "common.h"

#include <crypt.h>
#include <string.h>

/* yescrypt, the same scheme Ubuntu uses for /etc/shadow. It is slow on purpose
 * and every hash has its own random salt. */
char *password_hash(const char *password)
{
    char *salt = crypt_gensalt_ra("$y$", 0, NULL, 0);
    char *hash = salt ? crypt(password, salt) : NULL;
    return hash && hash[0] != '*' ? strdup(hash) : NULL;
}

bool password_check(const char *password, const char *hash)
{
    const char *again = crypt(password, hash);
    if (!again || again[0] == '*' || strlen(again) != strlen(hash))
        return false;
    unsigned char diff = 0;                 /* compare without stopping early */
    for (size_t i = 0; hash[i]; i++)
        diff |= (unsigned char)(again[i] ^ hash[i]);
    return diff == 0;
}
