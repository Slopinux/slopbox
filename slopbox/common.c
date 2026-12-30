/*
 * Shared helpers for the slopbox commands: diagnostics, numeric parsing, paths and
 * small filesystem operations. Nothing here uses a shell.
 */

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <slopio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "common.h"

const char *box_progname = "slopbox";

/* A command and the final stdout check can observe the same failed write.
 * Each slopbox process dispatches exactly one command. */
void box_write_error(void)
{
    static int reported;

    if (!reported) {
        reported = 1;
        box_error("write error");
    }
}

void box_error(const char *format, ...)
{
    va_list ap;

    (void)fprintf(stderr, "%s: ", box_progname);
    va_start(ap, format);
    (void)vfprintf(stderr, format, ap);
    va_end(ap);
    (void)fputc('\n', stderr);
}

void box_perror(const char *path)
{
    (void)fprintf(stderr, "%s: %s: %s\n", box_progname, path, strerror(errno));
}

int box_usage(const char *usage)
{
    (void)fprintf(stderr, "usage: %s %s\n", box_progname, usage);
    return 2;
}

int box_parse_uint(const char *text, unsigned int *value)
{
    unsigned long long number = 0;

    if (text == NULL || *text == '\0')
        return -1;
    while (*text != '\0') {
        unsigned int digit;

        if (*text < '0' || *text > '9')
            return -1;
        digit = (unsigned int)(*text - '0');
        if (number > (0xffffffffULL - digit) / 10ULL)
            return -1;
        number = number * 10ULL + digit;
        text++;
    }
    *value = (unsigned int)number;
    return 0;
}

int box_parse_octal(const char *text, unsigned int *value)
{
    unsigned long long number = 0;
    int any = 0;

    if (text == NULL || *text == '\0')
        return -1;
    while (*text != '\0') {
        unsigned int digit;

        if (*text < '0' || *text > '7')
            return -1;
        digit = (unsigned int)(*text - '0');
        if (number > (0xffffffffULL - digit) / 8ULL)
            return -1;
        number = number * 8ULL + digit;
        any = 1;
        text++;
    }
    if (!any)
        return -1;
    *value = (unsigned int)number;
    return 0;
}

int box_parse_number(const char *text, long long *value)
{
    const unsigned long long max = ~0ULL >> 1;
    int negative = 0;
    unsigned long long number = 0;
    unsigned int base = 10;
    int any = 0;

    if (text == NULL || *text == '\0') {
        errno = EINVAL;
        return -1;
    }
    if (*text == '+' || *text == '-') {
        negative = *text == '-';
        text++;
    }
    if (text[0] == '0' && (text[1] == 'x' || text[1] == 'X')) {
        base = 16;
        text += 2;
    }
    while (*text != '\0') {
        unsigned int digit;

        if (*text >= '0' && *text <= '9')
            digit = (unsigned int)(*text - '0');
        else if (base == 16 && *text >= 'a' && *text <= 'f')
            digit = (unsigned int)(*text - 'a' + 10);
        else if (base == 16 && *text >= 'A' && *text <= 'F')
            digit = (unsigned int)(*text - 'A' + 10);
        else {
            errno = EINVAL;
            return -1;
        }
        if (digit >= base) {
            errno = EINVAL;
            return -1;
        }
        if (number > (0xffffffffffffffffULL - digit) / base) {
            errno = ERANGE;
            return -1;
        }
        number = number * base + digit;
        any = 1;
        text++;
    }
    if (!any) {
        errno = EINVAL;
        return -1;
    }
    if (negative) {
        if (number > max + 1ULL) {
            errno = ERANGE;
            return -1;
        }
        *value = number == max + 1ULL ? (-(long long)max) - 1 :
                                        -(long long)number;
    } else {
        if (number > max) {
            errno = ERANGE;
            return -1;
        }
        *value = (long long)number;
    }
    return 0;
}

int box_parse_owner(const char *text, uid_t *uid, gid_t *gid)
{
    char copy[128];
    char *colon;
    unsigned int owner;
    unsigned int group = (unsigned int)-1;
    size_t length = strlen(text);

    if (length >= sizeof copy)
        return -1;
    (void)strcpy(copy, text);
    colon = strchr(copy, ':');
    if (colon != NULL) {
        *colon = '\0';
        if (colon[1] != '\0' && box_parse_uint(colon + 1, &group) != 0)
            return -1;
    }
    if (copy[0] == '\0')
        owner = (unsigned int)-1;
    else if (box_parse_uint(copy, &owner) != 0)
        return -1;
    *uid = (uid_t)owner;
    *gid = (gid_t)group;
    return 0;
}

FILE *box_open_input(const char *path, int *close_it)
{
    if (strcmp(path, "-") == 0) {
        *close_it = 0;
        return stdin;
    }
    *close_it = 1;
    return fopen(path, "rb");
}

char *box_path_join(const char *directory, const char *name)
{
    size_t dir_len = strlen(directory);
    size_t name_len = strlen(name);
    int slash = dir_len != 0 && directory[dir_len - 1] != '/';
    char *path;

    if (name_len > (size_t)-1 - dir_len - 2)
        return NULL;
    path = malloc(dir_len + (size_t)slash + name_len + 1);
    if (path == NULL)
        return NULL;
    memcpy(path, directory, dir_len);
    if (slash)
        path[dir_len++] = '/';
    memcpy(path + dir_len, name, name_len + 1);
    return path;
}

const char *box_basename(const char *path)
{
    const char *slash = strrchr(path, '/');

    return slash == NULL ? path : slash + 1;
}

int box_is_dot(const char *name)
{
    return strcmp(name, ".") == 0 || strcmp(name, "..") == 0;
}

/* Shell-style matching with `*` and `?`; brackets are literal. */
int box_glob_match(const char *pattern, const char *text)
{
    const char *star = NULL;
    const char *retry = NULL;

    while (*text != '\0') {
        if (*pattern == '?' || (*pattern != '*' && *pattern == *text)) {
            pattern++;
            text++;
        } else if (*pattern == '*') {
            star = pattern++;
            retry = text;
        } else if (star != NULL) {
            pattern = star + 1;
            text = ++retry;
        } else {
            return 0;
        }
    }
    while (*pattern == '*')
        pattern++;
    return *pattern == '\0';
}

void box_mode_string(mode_t mode, char result[11])
{
    static const char *const rwx = "rwxrwxrwx";
    int i;

    result[0] = S_ISDIR(mode) ? 'd' :
                S_ISLNK(mode) ? 'l' :
                S_ISCHR(mode) ? 'c' :
                S_ISBLK(mode) ? 'b' :
                S_ISFIFO(mode) ? 'p' :
                S_ISSOCK(mode) ? 's' : '-';
    for (i = 0; i < 9; i++)
        result[i + 1] = (mode & (1U << (8 - i))) ? rwx[i] : '-';
    /* In the place of an x, and as a capital letter where there is none (POSIX ls). */
    if (mode & S_ISUID)
        result[3] = (mode & S_IXUSR) ? 's' : 'S';
    if (mode & S_ISGID)
        result[6] = (mode & S_IXGRP) ? 's' : 'S';
    if (mode & S_ISVTX)
        result[9] = (mode & S_IXOTH) ? 't' : 'T';
    result[10] = '\0';
}

int box_read_all(FILE *stream, char **data, size_t *length)
{
    size_t capacity = 4096;
    size_t used = 0;
    char *buffer = malloc(capacity);

    if (buffer == NULL) {
        errno = ENOMEM;
        return -1;
    }
    for (;;) {
        size_t got;

        if (used == capacity) {
            char *grown;

            if (capacity > (size_t)-1 / 2) {
                free(buffer);
                errno = ENOMEM;
                return -1;
            }
            capacity *= 2;
            grown = realloc(buffer, capacity);
            if (grown == NULL) {
                free(buffer);
                errno = ENOMEM;
                return -1;
            }
            buffer = grown;
        }
        got = fread(buffer + used, 1, capacity - used, stream);
        used += got;
        if (got == 0)
            break;
    }
    if (ferror(stream)) {
        free(buffer);
        return -1;
    }
    *data = buffer;
    *length = used;
    return 0;
}

int box_safe_removal(const char *path)
{
    size_t end = strlen(path);
    size_t start;
    size_t name_length;

    while (end > 1 && path[end - 1] == '/')
        end--;
    if (end == 1 && path[0] == '/') {
        box_error("refusing to remove '%s'", path);
        return -1;
    }
    start = end;
    while (start > 0 && path[start - 1] != '/')
        start--;
    name_length = end - start;
    if ((name_length == 1 && path[start] == '.') ||
        (name_length == 2 && path[start] == '.' && path[start + 1] == '.')) {
        box_error("refusing to remove '%s'", path);
        return -1;
    }
    return 0;
}

/* Resolve each child only inside its open parent. Neither a rename nor
 * replacing a directory with a symlink can redirect the next lookup. */
static int remove_at(int parent, const char *path, int force, int require_dir)
{
    struct stat st;

    if (fstatat(parent, path, &st, AT_SYMLINK_NOFOLLOW) != 0) {
        if (force && errno == ENOENT)
            return 0;
        box_perror(path);
        return -1;
    }
    if (S_ISDIR(st.st_mode)) {
        int fd = openat(parent, path, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        DIR *dir;
        struct dirent *entry;
        struct stat opened;

        if (fd < 0 || fstat(fd, &opened) != 0) {
            box_perror(path);
            if (fd >= 0)
                (void)close(fd);
            return -1;
        }
        if (opened.st_dev != st.st_dev || opened.st_ino != st.st_ino) {
            box_error("%s: directory changed", path);
            (void)close(fd);
            return -1;
        }
        dir = fdopendir(fd);
        if (dir == NULL) {
            box_perror(path);
            (void)close(fd);
            return -1;
        }
        for (;;) {
            errno = 0;
            entry = readdir(dir);
            if (entry == NULL)
                break;
            if (!box_is_dot(entry->d_name) &&
                remove_at(fd, entry->d_name, force, 0) != 0) {
                (void)closedir(dir);
                return -1;
            }
        }
        if (errno != 0) {
            box_perror(path);
            (void)closedir(dir);
            return -1;
        }
        if (closedir(dir) != 0) {
            box_perror(path);
            return -1;
        }
    } else if (require_dir) {
        box_error("%s: not a directory", path);
        return -1;
    }
    if (unlinkat(parent, path, S_ISDIR(st.st_mode) ? AT_REMOVEDIR : 0) != 0) {
        if (!(force && errno == ENOENT)) {
            box_perror(path);
            return -1;
        }
    }
    return 0;
}

int box_remove_tree(const char *path, int force)
{
    size_t n = strlen(path);
    char *copy = strdup(path);
    char *base;
    int parent = AT_FDCWD, result;

    if (copy == NULL) {
        box_perror(path);
        return -1;
    }
    while (n > 1 && copy[n - 1] == '/')
        copy[--n] = '\0';
    base = strrchr(copy, '/');
    if (base != NULL) {
        *base++ = '\0';
        parent = open(*copy ? copy : "/", O_PATH | O_DIRECTORY | O_CLOEXEC);
        if (parent < 0) {
            int missing = force && errno == ENOENT;
            if (!missing)
                box_perror(path);
            free(copy);
            return missing ? 0 : -1;
        }
    } else {
        base = copy;
    }
    result = remove_at(parent, base, force, path[n] == '/');
    free(copy);
    if (parent != AT_FDCWD && close(parent) != 0) {
        box_perror(path);
        return -1;
    }
    return result;
}

/* Opens the directory that holds the last component of PATH, which *LEAF points to. A
 * relative PATH starts at the directory BASE. */
int box_open_parent(int base, const char *path, const char **leaf)
{
    const char *slash = strrchr(path, '/');
    char *dir = strdup(slash != NULL ? path : ".");
    int fd;

    if (dir == NULL)
        return -1;
    if (slash != NULL)
        dir[slash - path + 1] = '\0';
    *leaf = slash != NULL ? slash + 1 : path;
    fd = openat(base, dir, O_PATH | O_DIRECTORY | O_CLOEXEC);
    free(dir);
    return fd;
}

/* Makes something new in the directory PARENT that gets the name LEAF with renameat() when it
 * is complete. NAME becomes its temporary name, .COMMAND-PID-N, which is never LEAF: no
 * unfinished file may have the final name. It is a file with MODE, less the umask, and the
 * result is its descriptor; or a symbolic link to TARGET or a second name of the file TARGET,
 * and the result is 0. Or it is -1, with errno. */
int box_make_temporary(int parent, const char *leaf, enum box_kind kind, const char *target,
                       mode_t mode, char name[BOX_TEMPORARY_SIZE])
{
    for (unsigned int i = 0; i < 100; i++) {
        int made = -1;

        (void)snprintf(name, BOX_TEMPORARY_SIZE, ".%s-%d-%u", box_progname, (int)getpid(), i);
        if (strcmp(name, leaf) == 0)
            errno = EEXIST;
        else if (kind == BOX_SYMLINK)
            made = symlinkat(target, parent, name);
        else if (kind == BOX_HARDLINK)
            made = linkat(AT_FDCWD, target, parent, name, 0);
        else
            made = openat(parent, name, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC,
                          mode);
        if (made >= 0 || errno != EEXIST)
            return made;
    }
    return -1;
}

static int copy_content(int input, int output, const char *source, const char *destination)
{
    char buffer[8192];
    ssize_t got;

    while ((got = read(input, buffer, sizeof buffer)) > 0) {
        if (slop_write_all(output, buffer, (size_t)got) != 0) {
            box_perror(destination);
            return -1;
        }
    }
    if (got < 0) {
        box_perror(source);
        return -1;
    }
    return 0;
}

/* Gives the complete file its name LEAF in the directory PARENT, where nothing had that name:
 * OUTPUT, a file without a name, or TEMPORARY if that is not empty. */
static int publish(int output, int parent, const char *temporary, const char *leaf)
{
    struct stat st;

    if (*temporary == '\0')
        return linkat(output, "", parent, leaf, AT_EMPTY_PATH);
    if (fstatat(parent, leaf, &st, AT_SYMLINK_NOFOLLOW) == 0) {
        errno = EEXIST;
        return -1;
    }
    return errno != ENOENT ? -1 : renameat(parent, temporary, parent, leaf);
}

int box_copy_file(const char *source, const char *destination, int preserve)
{
    char temporary[BOX_TEMPORARY_SIZE] = "";
    struct stat src;
    struct stat dst;
    int input = -1;
    int output = -1;
    int parent = -1;
    const char *leaf = destination;
    int result = -1;

    input = open(source, O_RDONLY | O_CLOEXEC);
    if (input < 0) {
        box_perror(source);
        return -1;
    }
    if (fstat(input, &src) != 0) {
        box_perror(source);
        goto done;
    }
    if (!S_ISREG(src.st_mode)) {
        box_error("%s: not a regular file", source);
        goto done;
    }
    /* Existing files retain their inode. For a new name, pin the directory
     * and publish only the completed inode. Where a file must have a name from the start, as
     * on FAT, it gets one of its own, and that is the only path ever unlinked here. */
    output = open(destination, O_WRONLY | O_CLOEXEC | O_NONBLOCK);
    if (output < 0 && errno == ENOENT) {
        parent = box_open_parent(AT_FDCWD, destination, &leaf);
        if (parent < 0) {
            box_perror(destination);
            goto done;
        }
        output = openat(parent, ".", O_WRONLY | O_TMPFILE | O_CLOEXEC,
                        preserve ? 0600 : src.st_mode & 0777);
        if (output < 0 && errno == EOPNOTSUPP) {
            output = box_make_temporary(parent, leaf, BOX_FILE, NULL,
                                        preserve ? 0600 : src.st_mode & 0777, temporary);
            if (output < 0)
                temporary[0] = '\0';
        }
    }
    if (output < 0 || fstat(output, &dst) != 0) {
        box_perror(destination);
        goto done;
    }
    if (!S_ISREG(dst.st_mode)) {
        box_error("%s: not a regular file", destination);
        goto done;
    }
    if (dst.st_dev == src.st_dev && dst.st_ino == src.st_ino) {
        box_error("%s and %s are the same file", source, destination);
        goto done;
    }
    if (((dst.st_mode & 06000) && fchmod(output, dst.st_mode & 01777) != 0) ||
        ftruncate(output, 0) != 0) {
        box_perror(destination);
        goto done;
    }
    if (copy_content(input, output, source, destination) != 0)
        goto done;
    /* cp does not preserve ownership, so never transfer set-ID bits. */
    if (preserve && fchmod(output, src.st_mode & 01777) != 0) {
        box_perror(destination);
        goto done;
    }
    result = 0;
done:
    if (input >= 0 && close(input) != 0) {
        box_perror(source);
        result = -1;
    }
    if (result == 0 && parent >= 0 && publish(output, parent, temporary, leaf) != 0) {
        box_perror(destination);
        result = -1;
    }
    if (result != 0 && temporary[0] != '\0' && unlinkat(parent, temporary, 0) != 0)
        box_error("%s: cannot remove the unfinished copy %s", destination, temporary);
    if (output >= 0 && close(output) != 0) {
        box_perror(destination);
        result = -1;
    }
    if (parent >= 0 && close(parent) != 0) {
        box_perror(destination);
        result = -1;
    }
    return result;
}

static int same_inode(const struct stat *a, const struct stat *b)
{
    return a->st_dev == b->st_dev && a->st_ino == b->st_ino;
}

/* Whether NAME is still the file of BEFORE, with the content that it had then. */
static int is_unchanged(int parent, const char *name, const struct stat *before)
{
    struct stat now;

    return fstatat(parent, name, &now, AT_SYMLINK_NOFOLLOW) == 0 && same_inode(&now, before) &&
           now.st_size == before->st_size && now.st_mtim.tv_sec == before->st_mtim.tv_sec &&
           now.st_mtim.tv_nsec == before->st_mtim.tv_nsec;
}

/* Gives the new file OUTPUT the owner, group and mode of SRC. POSIX: what cannot be kept is
 * reported, but it is no failure of mv, and without the owner there are no set-ID bits. */
static void keep_owner_and_mode(int output, const struct stat *src, const char *destination)
{
    mode_t mode = src->st_mode & 07777;

    if (fchown(output, src->st_uid, src->st_gid) != 0) {
        mode &= 01777;
        (void)fchown(output, (uid_t)-1, src->st_gid);
        box_error("%s: the owner or group cannot be kept", destination);
    }
    if (fchmod(output, mode) != 0)
        box_error("%s: the mode cannot be kept", destination);
}

/* Puts the names in the directory on the disk. One that this user cannot read is left out. */
static int sync_directory(int parent)
{
    int fd = openat(parent, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    int result;

    if (fd < 0)
        return errno == EACCES ? 0 : -1;
    result = fsync(fd);
    return close(fd) != 0 ? -1 : result;
}

/* Moves a file or a symbolic link where rename() cannot, to another filesystem. The copy is
 * complete and on the disk under a name of its own before it gets the name DESTINATION, and
 * SOURCE is removed last. So a failure at any point leaves at least one whole file. */
int box_move_file(const char *source, const char *destination)
{
    struct stat src, dst;
    struct timespec times[2];
    const char *from = source, *to = destination;
    char target[4096], temporary[BOX_TEMPORARY_SIZE];
    int source_dir = -1, target_dir = -1, input = -1, output = -1;
    int made = -1, result = -1;

    if (lstat(source, &src) != 0) {
        box_perror(source);
        return -1;
    }
    if (!S_ISREG(src.st_mode) && !S_ISLNK(src.st_mode)) {
        box_error("%s: only files and symbolic links can be moved to another filesystem", source);
        return -1;
    }
    source_dir = box_open_parent(AT_FDCWD, source, &from);
    if (source_dir < 0) {
        box_perror(source);
        goto done;
    }
    target_dir = box_open_parent(AT_FDCWD, destination, &to);
    if (target_dir < 0) {
        box_perror(destination);
        goto done;
    }
    if (fstatat(target_dir, to, &dst, AT_SYMLINK_NOFOLLOW) == 0) {
        /* A second mount of one filesystem shows the same file under both names. */
        if (same_inode(&src, &dst)) {
            box_error("%s and %s are the same file", source, destination);
            goto done;
        }
        if (S_ISDIR(dst.st_mode)) {
            box_error("%s: is a directory", destination);
            goto done;
        }
    } else if (errno != ENOENT) {
        box_perror(destination);
        goto done;
    }

    if (S_ISLNK(src.st_mode)) {
        ssize_t length = readlinkat(source_dir, from, target, sizeof target);

        if (length < 0 || (size_t)length == sizeof target) {
            box_error("%s: cannot read the symbolic link", source);
            goto done;
        }
        target[length] = '\0';
    } else {
        input = openat(source_dir, from, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
        if (input < 0) {
            box_perror(source);
            goto done;
        }
    }
    made = S_ISLNK(src.st_mode) ?
        box_make_temporary(target_dir, to, BOX_SYMLINK, target, 0, temporary) :
        box_make_temporary(target_dir, to, BOX_FILE, NULL, 0600, temporary);
    if (made < 0) {
        box_perror(destination);
        goto done;
    }
    if (S_ISREG(src.st_mode))
        output = made;
    if (output >= 0) {
        if (copy_content(input, output, source, destination) != 0)
            goto done;
        keep_owner_and_mode(output, &src, destination);
    }
    times[0] = src.st_atim;
    times[1] = src.st_mtim;
    if (utimensat(target_dir, temporary, times, AT_SYMLINK_NOFOLLOW) != 0)
        box_error("%s: the times cannot be kept", destination);
    if (output >= 0 && fsync(output) != 0) {
        box_perror(destination);
        goto done;
    }
    if (!is_unchanged(source_dir, from, &src)) {
        box_error("%s: changed while it was copied", source);
        goto done;
    }
    if (renameat(target_dir, temporary, target_dir, to) != 0) {
        box_perror(destination);
        goto done;
    }
    made = -1;
    if (sync_directory(target_dir) != 0) {
        box_perror(destination);
        goto done;
    }
    if (!is_unchanged(source_dir, from, &src)) {
        box_error("%s: changed while it was copied, and is not removed", source);
        goto done;
    }
    if (unlinkat(source_dir, from, 0) != 0) {
        box_perror(source);
        goto done;
    }
    result = 0;
done:
    if (made >= 0 && unlinkat(target_dir, temporary, 0) != 0)
        box_error("%s: cannot remove the unfinished copy %s", destination, temporary);
    if (input >= 0)
        (void)close(input);
    if (output >= 0)
        (void)close(output);
    if (source_dir >= 0)
        (void)close(source_dir);
    if (target_dir >= 0)
        (void)close(target_dir);
    return result;
}
