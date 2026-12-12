/* Reads a CGI request from the environment and stdin, and writes the response. */
#include "web.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

#define MAX_FIELDS 64
#define MAX_BODY   65536

struct field { char *name, *value; };
struct fields { struct field f[MAX_FIELDS]; int count; };

const char *path;
bool is_post;

static struct fields url_fields, body_fields;
static char *headers, *body;
static size_t headers_len, body_len;
static FILE *header_out, *body_out;

static const char *env(const char *name)
{
    const char *s = getenv(name);
    return s ? s : "";
}

static int hex(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    c = (char)tolower((unsigned char)c);
    return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

/* Decodes %XX and '+' in place. Fails on bad escapes, NUL bytes and bad UTF-8. */
static bool url_decode(char *s)
{
    char *w = s;
    for (char *r = s; *r; r++) {
        if (*r == '+') {
            *w++ = ' ';
        } else if (*r == '%') {
            int hi = hex(r[1]), lo = hi < 0 ? -1 : hex(r[2]);
            if (lo < 0 || (hi == 0 && lo == 0))
                return false;
            *w++ = (char)(hi * 16 + lo);
            r += 2;
        } else {
            *w++ = *r;
        }
    }
    *w = '\0';
    return mbstowcs(NULL, s, 0) != (size_t)-1;
}

static void parse_fields(char *text, struct fields *to)
{
    char *save, *pair;
    for (pair = strtok_r(text, "&", &save); pair; pair = strtok_r(NULL, "&", &save)) {
        char *value = strchr(pair, '=');
        if (!value)
            continue;
        *value++ = '\0';
        if (to->count == MAX_FIELDS || !url_decode(pair) || !url_decode(value))
            page_error(400, "Bad request", "The form data could not be read.");
        to->f[to->count++] = (struct field){ pair, value };
    }
}

static const char *lookup(const struct fields *in, const char *name)
{
    for (int i = 0; i < in->count; i++)
        if (strcmp(in->f[i].name, name) == 0)
            return in->f[i].value;
    return "";
}

void http_read_request(void)
{
    header_out = open_memstream(&headers, &headers_len);
    body_out = open_memstream(&body, &body_len);
    if (!header_out || !body_out)
        abort();

    path = *env("PATH_INFO") ? env("PATH_INFO") : "/";
    const char *method = env("REQUEST_METHOD");
    is_post = strcmp(method, "POST") == 0;
    if (!is_post && strcmp(method, "GET") != 0 && strcmp(method, "HEAD") != 0)
        page_error(405, "Not allowed", "That request method is not supported.");
    parse_fields(strdup(env("QUERY_STRING")), &url_fields);

    if (is_post) {
        long long length;
        if (!parse_int(env("CONTENT_LENGTH"), 0, MAX_BODY, &length) ||
            strncasecmp(env("CONTENT_TYPE"), "application/x-www-form-urlencoded", 33) != 0)
            page_error(400, "Bad request", "The form data could not be read.");
        char *text = calloc(1, (size_t)length + 1);
        size_t got = 0;
        while (got < (size_t)length) {      /* read() may return only part of it */
            ssize_t n = read(STDIN_FILENO, text + got, (size_t)length - got);
            if (n <= 0)
                break;
            got += (size_t)n;
        }
        parse_fields(text, &body_fields);
    }
}

const char *query(const char *name) { return lookup(&url_fields, name); }
const char *form(const char *name) { return lookup(&body_fields, name); }

const char *form_trim(const char *name)
{
    char *s = strdup(form(name));
    while (isspace((unsigned char)*s))
        s++;
    for (size_t n = strlen(s); n && isspace((unsigned char)s[n - 1]); n--)
        s[n - 1] = '\0';
    return s;
}

const char *cookie(const char *name)
{
    char *save, *copy = strdup(env("HTTP_COOKIE"));
    size_t n = strlen(name);
    for (char *c = strtok_r(copy, "; ", &save); c; c = strtok_r(NULL, "; ", &save))
        if (strncmp(c, name, n) == 0 && c[n] == '=')
            return c + n + 1;
    return "";
}

void set_cookie(const char *name, const char *value, long max_age)
{
    fprintf(header_out, "Set-Cookie: %s=%s; Path=/; Max-Age=%ld; HttpOnly; SameSite=Lax\r\n",
            name, value, max_age);
}

void out(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vfprintf(body_out, fmt, ap);
    va_end(ap);
}

const char *esc(const char *s)
{
    char *text;
    size_t len;
    FILE *f = open_memstream(&text, &len);
    if (!f)
        abort();
    for (; *s; s++) {
        switch (*s) {
        case '&':  fputs("&amp;", f);  break;
        case '<':  fputs("&lt;", f);   break;
        case '>':  fputs("&gt;", f);   break;
        case '"':  fputs("&quot;", f); break;
        case '\'': fputs("&#39;", f);  break;
        default:   fputc(*s, f);
        }
    }
    fclose(f);
    return text;
}

const char *url_encode(const char *s)
{
    char *text = malloc(strlen(s) * 3 + 1), *w = text;
    if (!text)
        abort();
    for (; *s; s++) {
        if (isalnum((unsigned char)*s) || strchr("-_.~", *s))
            *w++ = *s;
        else
            w += sprintf(w, "%%%02X", (unsigned char)*s);
    }
    *w = '\0';
    return text;
}

void http_finish(int status)
{
    fclose(header_out);
    fclose(body_out);
    printf("Status: %d\r\nContent-Type: text/html; charset=utf-8\r\nCache-Control: no-store\r\n%s\r\n",
           status, headers);
    fwrite(body, 1, body_len, stdout);
    fflush(stdout);
    exit(0);
}

void redirect(const char *to)
{
    fprintf(header_out, "Location: %s\r\n", to);
    http_finish(303);
}
