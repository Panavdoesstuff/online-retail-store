/* The activity log is written by many processes at once: every website request
 * is its own process, and orderd forks one per order. fcntl() record locks let
 * one writer in at a time, while readers share. */
#include "common.h"

#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static bool lock_file(int fd, short type)
{
    struct flock lk = { .l_type = type, .l_whence = SEEK_SET };  /* length 0 = whole file */
    int rc;
    while ((rc = fcntl(fd, F_SETLKW, &lk)) < 0 && errno == EINTR)
        ;
    return rc == 0;
}

void activity(const char *fmt, ...)
{
    char when[32], *message, *line;
    time_t now = time(NULL);
    struct tm tm;
    va_list ap;

    va_start(ap, fmt);
    if (vasprintf(&message, fmt, ap) < 0)
        abort();
    va_end(ap);
    strftime(when, sizeof when, "%Y-%m-%d %H:%M:%S", localtime_r(&now, &tm));
    line = format("%s [pid %d] %s\n", when, (int)getpid(), message);

    int fd = open(ACTIVITY_LOG, O_WRONLY | O_APPEND | O_CREAT | O_CLOEXEC, 0640);
    if (fd >= 0 && lock_file(fd, F_WRLCK)) {
        if (dprintf(fd, "%s", line) < 0)
            perror("activity log");
    } else {
        perror("activity log");
    }
    if (fd >= 0)
        close(fd);                          /* closing also releases the lock */
    free(line);
    free(message);
}

char *activity_tail(size_t max_bytes)
{
    char *text = calloc(1, max_bytes + 1);
    struct stat st;
    int fd = open(ACTIVITY_LOG, O_RDONLY | O_CLOEXEC);

    if (!text)
        abort();
    if (fd < 0)
        return text;
    if (lock_file(fd, F_RDLCK) && fstat(fd, &st) == 0) {
        off_t start = st.st_size > (off_t)max_bytes ? st.st_size - (off_t)max_bytes : 0;
        ssize_t n = pread(fd, text, max_bytes, start);
        text[n > 0 ? n : 0] = '\0';
    }
    close(fd);
    return text;
}
