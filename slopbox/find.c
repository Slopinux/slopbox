/*
 * find: walk directory trees without following symlinks (Stage 4 #5).
 *
 * walk.c goes through the tree, so a directory swapped for a symlink while find walks it
 * cannot redirect the walk (issue #134).
 */

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "common.h"

struct find_options {
    const char *name;
    char type;
};

static int matches_type(mode_t mode, char type)
{
    if (type == 'f')
        return S_ISREG(mode);
    if (type == 'd')
        return S_ISDIR(mode);
    if (type == 'l')
        return S_ISLNK(mode);
    return 1;
}

static int print_entry(struct box_walk *walk, int parent, const char *name, const char *path,
                       const struct stat *st)
{
    const struct find_options *options = walk->options;

    (void)parent;
    (void)name;
    if ((options->name == NULL ||
         box_glob_match(options->name, box_basename(path))) &&
        matches_type(st->st_mode, options->type)) {
        if (fputs(path, stdout) == EOF || fputc('\n', stdout) == EOF) {
            box_write_error();
            return -1;
        }
    }
    return 0;
}

static int find_path(const char *path, const struct find_options *options)
{
    struct box_walk walk = { print_entry, NULL, 0, options };

    return box_walk_tree(&walk, AT_FDCWD, path, path);
}

int cmd_find(int argc, char **argv)
{
    struct find_options options;
    int first = 1;
    int paths_end;
    int result = 0;

    (void)memset(&options, 0, sizeof options);
    while (first < argc && argv[first][0] != '-')
        first++;
    paths_end = first;
    while (first < argc) {
        if (strcmp(argv[first], "--") == 0) {
            first++;
            if (first != argc)
                return box_usage("[PATH...] [-name PATTERN] [-type f|d|l]");
            break;
        }
        if (strcmp(argv[first], "-name") == 0) {
            if (++first >= argc)
                return box_usage("[PATH...] [-name PATTERN] [-type f|d|l]");
            options.name = argv[first];
        } else if (strcmp(argv[first], "-type") == 0) {
            if (++first >= argc || argv[first][0] == '\0' ||
                argv[first][1] != '\0' ||
                (argv[first][0] != 'f' && argv[first][0] != 'd' &&
                 argv[first][0] != 'l'))
                return box_usage("[PATH...] [-name PATTERN] [-type f|d|l]");
            options.type = argv[first][0];
        } else if (strcmp(argv[first], "-print") != 0) {
            return box_usage("[PATH...] [-name PATTERN] [-type f|d|l]");
        }
        first++;
    }
    if (paths_end == 1) {
        if (find_path(".", &options) != 0)
            result = 1;
    } else {
        for (int i = 1; i < paths_end; i++) {
            if (find_path(argv[i], &options) != 0)
                result = 1;
        }
    }
    return result;
}
