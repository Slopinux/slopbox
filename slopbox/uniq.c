/*
 * uniq: filter adjacent equal lines. Supports -c (prefix each group with its
 * count), -d (only groups of at least two) and -u (only lines occurring once).
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "common.h"

struct uniq_options {
    int count;
    int duplicates;
    int unique;
};

static int emit_group(const struct uniq_options *options, const char *line,
                      size_t length, unsigned long long count)
{
    if (options->duplicates && count < 2)
        return 0;
    if (options->unique && count != 1)
        return 0;
    if (options->count && printf("%7llu ", count) < 0)
        return -1;
    if (length > 0 && fwrite(line, 1, length, stdout) != length)
        return -1;
    return fputc('\n', stdout) == EOF ? -1 : 0;
}

int cmd_uniq(int argc, char **argv)
{
    struct uniq_options options = { 0, 0, 0 };
    int first = 1;
    const char *path = NULL;
    FILE *in;
    int close_it;
    struct box_lines lines = { 0 };
    char *previous = NULL; /* the line of the group */
    size_t previous_length = 0;
    size_t previous_capacity = 0;
    int got;
    unsigned long long count = 0;
    int have_group = 0;
    int result = 0;

    while (first < argc && argv[first][0] == '-' && argv[first][1] != '\0') {
        if (strcmp(argv[first], "--") == 0) {
            first++;
            break;
        }
        for (const char *p = argv[first] + 1; *p != '\0'; p++) {
            if (*p == 'c')
                options.count = 1;
            else if (*p == 'd')
                options.duplicates = 1;
            else if (*p == 'u')
                options.unique = 1;
            else
                return box_usage("[-c] [-d] [-u] [FILE]");
        }
        first++;
    }
    if (options.duplicates && options.unique)
        return box_usage("[-c] [-d] [-u] [FILE]");
    if (argc - first > 1)
        return box_usage("[-c] [-d] [-u] [FILE]");
    if (first < argc)
        path = argv[first];
    if (path != NULL && strcmp(path, "-") != 0) {
        in = fopen(path, "rb");
        if (in == NULL) {
            box_perror(path);
            return 1;
        }
        close_it = 1;
    } else {
        in = stdin;
        close_it = 0;
        path = NULL;
    }
    lines.fd = fileno(in);
    while ((got = box_next_line(&lines)) > 0) {
        if (have_group && lines.length == previous_length &&
            memcmp(previous, lines.line, previous_length) == 0) {
            count++;
            continue;
        }
        if (have_group && emit_group(&options, previous, previous_length, count) != 0) {
            box_write_error();
            result = 1;
            break;
        }
        while (previous_capacity < lines.length || previous == NULL) {
            if (box_grow(&previous, &previous_capacity) != 0) {
                got = -1;
                break;
            }
        }
        if (got < 0)
            break;
        memcpy(previous, lines.line, lines.length);
        previous_length = lines.length;
        count = 1;
        have_group = 1;
    }
    if (got < 0) {
        box_input_error(path == NULL ? "standard input" : path, "a line");
        result = 1;
    } else if (result == 0 && have_group &&
               emit_group(&options, previous, previous_length, count) != 0) {
        box_write_error();
        result = 1;
    }
    free(previous);
    free(lines.data);
    if (close_it && fclose(in) != 0) {
        box_perror(path);
        result = 1;
    }
    return result;
}
