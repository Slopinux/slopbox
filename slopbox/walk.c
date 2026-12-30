/*
 * The way through a directory tree for rm -r and find, however deep it is (slopbox-007).
 *
 * Symbolic links are never followed, and nothing that others do to the tree meanwhile leads out
 * of it. Every name is looked up only in its open directory, and an opened directory must be the
 * one that was looked at. Only the last levels stay open. A closed one is reached again through
 * ".." of its child, and it must have the same device and inode as before.
 */

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "common.h"

#define OPEN_LEVELS 32

struct level {
    const char *name; /* in the directory above */
    size_t path_length;
    dev_t dev;
    ino_t ino;
    int fd;   /* or -1 */
    DIR *dir; /* the owner of fd, or NULL */
    char *names; /* of what is in it, each with its '\0' */
    size_t length;
    size_t next;
    int failed;
};

struct tree {
    struct box_walk *walk;
    struct level *levels;
    size_t count;
    size_t capacity;
    char *path; /* of what is looked at, for messages and find */
    size_t path_capacity;
};

/* Appends TEXT and its '\0' at LENGTH. */
static int append(char **data, size_t *capacity, size_t length, const char *text)
{
    size_t size = strlen(text) + 1;

    if (*capacity - length < size) {
        size_t wanted = (length + size) * 2;
        char *grown = realloc(*data, wanted);

        if (grown == NULL)
            return -1;
        *data = grown;
        *capacity = wanted;
    }
    memcpy(*data + length, text, size);
    return 0;
}

static void close_level(struct level *level)
{
    if (level->dir != NULL)
        (void)closedir(level->dir);
    else if (level->fd >= 0)
        (void)close(level->fd);
    level->dir = NULL;
    level->fd = -1;
}

static void read_names(struct tree *tree, struct level *level)
{
    size_t capacity = 0;

    for (;;) {
        struct dirent *entry;

        errno = 0;
        entry = readdir(level->dir);
        if (entry == NULL && errno == 0)
            return;
        if (entry == NULL) {
            box_perror(tree->path);
            break;
        }
        if (box_is_dot(entry->d_name))
            continue;
        if (append(&level->names, &capacity, level->length, entry->d_name) != 0) {
            box_error("%s: out of memory", tree->path);
            break;
        }
        level->length += strlen(entry->d_name) + 1;
    }
    level->failed = 1;
}

/* Opens the directory NAME of PARENT, which ST describes, as the next level. */
static int enter(struct tree *tree, int parent, const char *name, const struct stat *st)
{
    struct level level = { .name = name, .path_length = strlen(tree->path) };
    struct stat opened;

    if (tree->count == tree->capacity) {
        size_t capacity = tree->capacity == 0 ? 16 : tree->capacity * 2;
        struct level *grown = realloc(tree->levels, capacity * sizeof *grown);

        if (grown == NULL) {
            box_error("%s: out of memory", tree->path);
            return -1;
        }
        tree->levels = grown;
        tree->capacity = capacity;
    }
    /* The operand of find may be a symbolic link with a slash at its end, which is followed. */
    level.fd = openat(parent, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (level.fd < 0 || fstat(level.fd, &opened) != 0) {
        box_perror(tree->path);
        close_level(&level);
        return -1;
    }
    if (opened.st_dev != st->st_dev || opened.st_ino != st->st_ino) {
        box_error("%s: directory changed", tree->path);
        close_level(&level);
        return -1;
    }
    level.dev = opened.st_dev;
    level.ino = opened.st_ino;
    level.dir = fdopendir(level.fd);
    if (level.dir == NULL) {
        box_perror(tree->path);
        close_level(&level);
        return -1;
    }
    read_names(tree, &level);
    tree->levels[tree->count++] = level;
    if (tree->count > OPEN_LEVELS)
        close_level(&tree->levels[tree->count - 1 - OPEN_LEVELS]);
    return 0;
}

/* Visits NAME of PARENT, and enters it if it is a directory. */
static int look(struct tree *tree, int parent, const char *name)
{
    struct stat st;

    if (fstatat(parent, name, &st, AT_SYMLINK_NOFOLLOW) != 0) {
        if (tree->walk->ignore_missing && errno == ENOENT)
            return 0;
        box_perror(tree->path);
        return -1;
    }
    if (tree->walk->visit(tree->walk, parent, name, tree->path, &st) != 0)
        return -1;
    return S_ISDIR(st.st_mode) ? enter(tree, parent, name, &st) : 0;
}

/* Opens the level above LEVEL again if it is closed. LEVEL let others be entered, so it can also
 * be searched for "..". */
static int open_above(struct level *above, const struct level *level)
{
    struct stat st;

    if (above->fd >= 0)
        return 0;
    above->fd = openat(level->fd, "..", O_PATH | O_DIRECTORY | O_CLOEXEC);
    return above->fd >= 0 && fstat(above->fd, &st) == 0 && st.st_dev == above->dev &&
           st.st_ino == above->ino ? 0 : -1;
}

/* Visits NAME of the directory PARENT, which messages call PATH, and everything in it. After an
 * error it goes on with the rest. Returns 0, or -1 if there was an error. */
int box_walk_tree(struct box_walk *walk, int parent, const char *name, const char *path)
{
    struct tree tree = { .walk = walk };
    int failed = 0;

    if (append(&tree.path, &tree.path_capacity, 0, path) != 0) {
        box_error("%s: out of memory", path);
        return -1;
    }
    if (look(&tree, parent, name) != 0)
        failed = 1;
    while (tree.count > 0) {
        struct level *level = &tree.levels[tree.count - 1];

        if (level->next < level->length) {
            const char *entry = level->names + level->next;
            size_t length = level->path_length;
            size_t index = tree.count - 1;
            int slash = length > 0 && tree.path[length - 1] != '/';

            level->next += strlen(entry) + 1;
            if ((slash && append(&tree.path, &tree.path_capacity, length, "/") != 0) ||
                append(&tree.path, &tree.path_capacity, length + (size_t)slash, entry) != 0) {
                box_error("%s: out of memory", entry);
                level->failed = 1;
            } else if (look(&tree, level->fd, entry) != 0) {
                tree.levels[index].failed = 1;
            }
        } else {
            struct level done = *level;
            int directory = parent;

            tree.path[done.path_length] = '\0';
            if (tree.count > 1 && open_above(level - 1, level) != 0) {
                box_error("%s: was moved meanwhile, so the rest is left out", tree.path);
                failed = 1;
                break;
            }
            tree.count--;
            if (tree.count > 0)
                directory = level[-1].fd;
            close_level(&done);
            free(done.names);
            if (!done.failed && walk->leave != NULL &&
                walk->leave(walk, directory, done.name, tree.path) != 0)
                done.failed = 1;
            if (done.failed && tree.count > 0)
                level[-1].failed = 1;
            else if (done.failed)
                failed = 1;
        }
    }
    while (tree.count > 0) {
        tree.count--;
        close_level(&tree.levels[tree.count]);
        free(tree.levels[tree.count].names);
    }
    free(tree.levels);
    free(tree.path);
    return failed ? -1 : 0;
}
