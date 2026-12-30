#ifndef SLOPBOX_COMMON_H
#define SLOPBOX_COMMON_H

#include <stddef.h>
#include <stdio.h>
#include <sys/stat.h>
#include <sys/types.h>

extern const char *box_progname;

void box_error(const char *format, ...) __attribute__((format(printf, 1, 2)));
void box_perror(const char *path);
void box_write_error(void);
int box_usage(const char *usage);

int box_parse_uint(const char *text, unsigned int *value);
int box_parse_octal(const char *text, unsigned int *value);
int box_parse_number(const char *text, long long *value);
int box_parse_owner(const char *text, uid_t *uid, gid_t *gid);

FILE *box_open_input(const char *path, int *close_it);
char *box_path_join(const char *directory, const char *name);
const char *box_basename(const char *path);
int box_is_dot(const char *name);
int box_glob_match(const char *pattern, const char *text);

void box_mode_string(mode_t mode, char result[11]);
int box_read_all(FILE *stream, char **data, size_t *length);

/* Start with only fd set, the rest 0, and free data at the end. */
struct box_lines {
    int fd;
    char *data;
    size_t start, end, capacity;
    int finished;
    const char *line;
    size_t length;
    int has_newline;
};
int box_next_line(struct box_lines *lines);
void box_limit_memory(size_t held, size_t size);
int box_grow(char **data, size_t *capacity);
void box_input_error(const char *name, const char *what);

int box_safe_removal(const char *path);

/* Each function returns 0, or -1 after its message. */
struct box_walk {
    int (*visit)(struct box_walk *walk, int parent, const char *name, const char *path,
                 const struct stat *st);
    /* After everything in the directory, if there was no error in it. May be NULL. */
    int (*leave)(struct box_walk *walk, int parent, const char *name, const char *path);
    int ignore_missing; /* what is gone when it is looked at is no error */
    const void *options;
};
int box_walk_tree(struct box_walk *walk, int parent, const char *name, const char *path);

int box_open_parent(int base, const char *path, const char **leaf);
enum box_kind { BOX_FILE, BOX_SYMLINK, BOX_HARDLINK };
#define BOX_TEMPORARY_SIZE 32
int box_make_temporary(int parent, const char *leaf, enum box_kind kind, const char *target,
                       mode_t mode, char name[BOX_TEMPORARY_SIZE]);
int box_copy_file(const char *source, const char *destination, int preserve);
int box_move_file(const char *source, const char *destination);

#endif
