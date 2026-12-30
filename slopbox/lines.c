/*
 * Input that may be larger than the memory: lines one after the other, and buffers that grow
 * only as far as the memory allows (issue #9).
 */

#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <unistd.h>

#include "common.h"

#define FIRST_CAPACITY (64UL * 1024UL)
#define LARGE_CAPACITY (16UL * 1024UL * 1024UL)

/* Call this before an allocation of SIZE bytes by a process that has HELD bytes. If that is much,
 * it lets the process use only three quarters of the memory that is free now, and what it has.
 * Without a limit the kernel promises more than it has and then ends a process, maybe another
 * one. It never raises a limit. */
void box_limit_memory(size_t held, size_t size)
{
    static const char label[] = "MemAvailable:";
    char text[1024];
    const char *p;
    unsigned long kib = 0;
    struct rlimit limit;
    ssize_t length;
    int fd;

    if (held < LARGE_CAPACITY && size < LARGE_CAPACITY - held)
        return;
    fd = open("/proc/meminfo", O_RDONLY | O_CLOEXEC);
    if (fd < 0)
        return;
    length = read(fd, text, sizeof text - 1);
    (void)close(fd);
    if (length <= 0)
        return;
    text[length] = '\0';
    p = strstr(text, label);
    if (p == NULL)
        return;
    for (p += sizeof label - 1; *p == ' '; p++)
        ;
    for (; *p >= '0' && *p <= '9' && kib < (1UL << 50); p++)
        kib = kib * 10 + (unsigned long)(*p - '0');
    if (getrlimit(RLIMIT_DATA, &limit) == 0 && held < limit.rlim_cur &&
        kib * 768 < limit.rlim_cur - held) {
        limit.rlim_cur = held + kib * 768;
        (void)setrlimit(RLIMIT_DATA, &limit);
    }
}

/* Makes the buffer larger. Returns 0, or -1 with ENOMEM and the buffer as it was. */
int box_grow(char **data, size_t *capacity)
{
    size_t wanted = *capacity == 0 ? FIRST_CAPACITY : *capacity * 2;
    char *grown;

    if (wanted < *capacity) {
        errno = ENOMEM;
        return -1;
    }
    if (wanted == LARGE_CAPACITY) /* once is enough for a buffer that grows */
        box_limit_memory(*capacity, wanted);
    grown = realloc(*data, wanted);
    if (grown == NULL && *capacity != 0) {
        wanted = *capacity + *capacity / 4;
        grown = realloc(*data, wanted);
    }
    if (grown == NULL) {
        errno = ENOMEM;
        return -1;
    }
    *data = grown;
    *capacity = wanted;
    return 0;
}

/* Reports why NAME could not be read; WHAT is what box_grow() had no memory for. */
void box_input_error(const char *name, const char *what)
{
    if (errno == ENOMEM)
        box_error("%s: %s is too large for the memory", name, what);
    else
        box_perror(name);
}

/* The next line of lines->fd, without its newline: lines->line and lines->length, until the
 * next call. The last one may have no newline. Returns 1, 0 at the end, or -1 with errno. */
int box_next_line(struct box_lines *lines)
{
    size_t scanned = lines->start;

    for (;;) {
        char *newline = NULL;
        ssize_t got;

        if (scanned < lines->end)
            newline = memchr(lines->data + scanned, '\n', lines->end - scanned);
        if (newline != NULL || (lines->finished && lines->start < lines->end)) {
            lines->line = lines->data + lines->start;
            lines->has_newline = newline != NULL;
            lines->length = newline != NULL ? (size_t)(newline - lines->line) :
                                              lines->end - lines->start;
            lines->start += lines->length + (size_t)lines->has_newline;
            return 1;
        }
        if (lines->finished)
            return 0;
        if (lines->start != 0) {
            lines->end -= lines->start;
            memmove(lines->data, lines->data + lines->start, lines->end);
            lines->start = 0;
        }
        scanned = lines->end;
        if (lines->end == lines->capacity && box_grow(&lines->data, &lines->capacity) != 0)
            return -1;
        got = read(lines->fd, lines->data + lines->end, lines->capacity - lines->end);
        if (got < 0)
            return -1;
        lines->finished = got == 0;
        lines->end += (size_t)got;
    }
}
