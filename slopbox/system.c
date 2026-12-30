/*
 * System-information commands for slopbox (Stage 4, D-021).
 */

#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/utsname.h>
#include <time.h>
#include <unistd.h>

#include "common.h"

extern char **environ;

int cmd_uname(int argc, char **argv)
{
    struct utsname u;
    int all = 0;
    int show_s = 0, show_n = 0, show_r = 0, show_v = 0, show_m = 0;
    int printed = 0;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-a") == 0)
            all = 1;
        else if (strcmp(argv[i], "-s") == 0)
            show_s = 1;
        else if (strcmp(argv[i], "-n") == 0)
            show_n = 1;
        else if (strcmp(argv[i], "-r") == 0)
            show_r = 1;
        else if (strcmp(argv[i], "-v") == 0)
            show_v = 1;
        else if (strcmp(argv[i], "-m") == 0)
            show_m = 1;
        else
            return box_usage("[-a] [-s] [-n] [-r] [-v] [-m]");
    }
    if (uname(&u) != 0) {
        box_perror("uname");
        return 1;
    }
    if (all) {
        show_s = show_n = show_r = show_v = show_m = 1;
    } else if (!show_s && !show_n && !show_r && !show_v && !show_m) {
        show_s = 1;
    }
#define PRINT_FIELD(flag, field)                                      \
    do {                                                              \
        if (flag) {                                                   \
            if (printed)                                              \
                (void)fputc(' ', stdout);                             \
            (void)fputs(field, stdout);                               \
            printed = 1;                                              \
        }                                                             \
    } while (0)
    PRINT_FIELD(show_s, u.sysname);
    PRINT_FIELD(show_n, u.nodename);
    PRINT_FIELD(show_r, u.release);
    PRINT_FIELD(show_v, u.version);
    PRINT_FIELD(show_m, u.machine);
#undef PRINT_FIELD
    (void)fputc('\n', stdout);
    return 0;
}

int cmd_env(int argc, char **argv)
{
    (void)argv;
    if (argc != 1)
        return box_usage("");
    for (char **entry = environ; entry != NULL && *entry != NULL; entry++)
        (void)puts(*entry);
    return 0;
}

/* The library has no clock_settime() yet, only this entry to the kernel, which returns -errno. */
extern long slop_syscall6(long number, long a1, long a2, long a3, long a4, long a5, long a6);
#define SYS_CLOCK_SETTIME 227L /* x86_64, clock_settime(2) */

#define RTC_SET_TIME 0x4024700aUL /* rtc(4) */
struct rtc_time { /* the members are those of struct tm */
    int second, minute, hour, day, month, year, weekday, yearday, isdst;
};
_Static_assert(sizeof(struct rtc_time) == 36, "struct rtc_time is 36 bytes");

/* Reads "YYYY-MM-DD HH:MM:SS", in local time or UTC. A time that does not exist is refused. */
static int parse_time(const char *text, int utc, time_t *result)
{
    static const char *const form = "dddd-dd-dd dd:dd:dd";
    int number[6] = { 0, 0, 0, 0, 0, 0 };
    int field = 0;
    struct tm tm, normal;

    for (size_t i = 0; i <= strlen(form); i++) {
        if (form[i] == 'd') {
            if (text[i] < '0' || text[i] > '9')
                return -1;
            number[field] = number[field] * 10 + (text[i] - '0');
        } else if (text[i] == form[i]) {
            field++;
        } else {
            return -1;
        }
    }
    (void)memset(&tm, 0, sizeof tm);
    tm.tm_year = number[0] - 1900;
    tm.tm_mon = number[1] - 1;
    tm.tm_mday = number[2];
    tm.tm_hour = number[3];
    tm.tm_min = number[4];
    tm.tm_sec = number[5];
    tm.tm_isdst = -1;
    normal = tm;
    *result = utc ? timegm(&normal) : mktime(&normal);
    return normal.tm_year == tm.tm_year && normal.tm_mon == tm.tm_mon &&
           normal.tm_mday == tm.tm_mday && normal.tm_hour == tm.tm_hour &&
           normal.tm_min == tm.tm_min && normal.tm_sec == tm.tm_sec ? 0 : -1;
}

/* Sets the clock of the system and then the hardware clock, which has UTC. A computer without
 * a hardware clock gets only a message: its system has the right time until it is off. */
static int set_clocks(time_t when)
{
    struct timespec now = { when, 0 };
    struct rtc_time rtc;
    struct tm tm;
    long error;
    int fd;
    int result = 0;

    error = slop_syscall6(SYS_CLOCK_SETTIME, CLOCK_REALTIME, (long)&now, 0, 0, 0, 0);
    if (error < 0) {
        errno = (int)-error;
        box_perror("cannot set the clock");
        return -1;
    }
    fd = open("/dev/rtc0", O_RDONLY | O_CLOEXEC);
    if (fd < 0 && (errno == ENOENT || errno == ENODEV || errno == ENXIO)) {
        box_error("there is no hardware clock, so the time is lost when the computer is off");
        return 0;
    }
    if (gmtime_r(&when, &tm) == NULL) {
        result = -1;
    } else {
        rtc.second = tm.tm_sec;
        rtc.minute = tm.tm_min;
        rtc.hour = tm.tm_hour;
        rtc.day = tm.tm_mday;
        rtc.month = tm.tm_mon;
        rtc.year = tm.tm_year;
        rtc.weekday = tm.tm_wday;
        rtc.yearday = tm.tm_yday;
        rtc.isdst = 0;
        if (fd < 0 || ioctl(fd, RTC_SET_TIME, &rtc) != 0)
            result = -1;
    }
    if (result != 0)
        box_perror("the system has the new time, but the hardware clock cannot be set");
    if (fd >= 0)
        (void)close(fd);
    return result;
}

int cmd_date(int argc, char **argv)
{
    static const char *const usage = "[-u] [-s \"YYYY-MM-DD HH:MM:SS\"] [+FORMAT]";
    const char *new_time = NULL;
    int result = 0;
    int utc = 0;
    const char *format = "%Y-%m-%d %H:%M:%S %Z";
    time_t now;
    struct tm tm;
    char buffer[512];

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-u") == 0) {
            utc = 1;
        } else if (argv[i][0] == '+') {
            format = argv[i] + 1;
        } else if (strcmp(argv[i], "-s") == 0 && i + 1 < argc) {
            new_time = argv[++i];
        } else {
            return box_usage(usage);
        }
    }
    if (new_time != NULL) {
        if (parse_time(new_time, utc, &now) != 0) {
            box_error("%s: not a time such as 2026-12-31 23:59:00", new_time);
            return 2;
        }
        if (set_clocks(now) != 0)
            result = 1;
    }
    now = time(NULL);
    if (now == (time_t)-1) {
        box_perror("time");
        return 1;
    }
    if (utc ? gmtime_r(&now, &tm) == NULL : localtime_r(&now, &tm) == NULL) {
        box_error("cannot convert the current time");
        return 1;
    }
    if (strftime(buffer, sizeof buffer, format, &tm) == 0)
        return 1;
    (void)puts(buffer);
    return result;
}

int cmd_id(int argc, char **argv)
{
    int only_uid = 0;
    int only_gid = 0;
    uid_t uid = getuid();
    gid_t gid = getgid();

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-u") == 0)
            only_uid = 1;
        else if (strcmp(argv[i], "-g") == 0)
            only_gid = 1;
        else
            return box_usage("[-u] [-g]");
    }
    if (only_uid && only_gid)
        return box_usage("[-u] [-g]");
    if (only_uid) {
        (void)printf("%u\n", (unsigned int)uid);
    } else if (only_gid) {
        (void)printf("%u\n", (unsigned int)gid);
    } else {
        struct passwd *pw = getpwuid(uid);
        struct group *gr = getgrgid(gid);
        gid_t groups[256];
        int count = getgroups(256, groups);

        (void)printf("uid=%u", (unsigned int)uid);
        if (pw != NULL)
            (void)printf("(%s)", pw->pw_name);
        (void)printf(" gid=%u", (unsigned int)gid);
        if (gr != NULL)
            (void)printf("(%s)", gr->gr_name);
        (void)printf(" groups=%u", (unsigned int)gid);
        if (gr != NULL)
            (void)printf("(%s)", gr->gr_name);
        for (int i = 0; count > 0 && i < count; i++) {
            struct group *extra;
            int duplicate = groups[i] == gid;

            for (int j = 0; !duplicate && j < i; j++) {
                if (groups[j] == groups[i])
                    duplicate = 1;
            }
            if (duplicate)
                continue;
            extra = getgrgid(groups[i]);
            (void)printf(",%u", (unsigned int)groups[i]);
            if (extra != NULL)
                (void)printf("(%s)", extra->gr_name);
        }
        (void)fputc('\n', stdout);
    }
    return 0;
}

int cmd_whoami(int argc, char **argv)
{
    uid_t uid;
    struct passwd *pw;

    (void)argv;
    if (argc != 1)
        return box_usage("");
    uid = getuid();
    pw = getpwuid(uid);
    if (pw != NULL)
        (void)puts(pw->pw_name);
    else
        (void)printf("%u\n", (unsigned int)uid);
    return 0;
}

/*
 * sleep SECONDS: wait a whole number of seconds (POSIX sleep without fractions or
 * suffixes; at most 100000000). A signal that does not end the process does not
 * shorten the wait.
 */
int cmd_sleep(int argc, char **argv)
{
    struct timespec left = { 0, 0 };
    const char *s;

    if (argc != 2 || argv[1][0] == '\0')
        return box_usage("SECONDS");
    for (s = argv[1]; *s != '\0'; s++) {
        if (*s < '0' || *s > '9' || left.tv_sec > 100000000 / 10) {
            box_error("%s: expected a whole number of seconds up to 100000000", argv[1]);
            return 2;
        }
        left.tv_sec = left.tv_sec * 10 + (*s - '0');
    }
    if (left.tv_sec > 100000000) {
        box_error("%s: expected a whole number of seconds up to 100000000", argv[1]);
        return 2;
    }
    while (nanosleep(&left, &left) != 0) {
        if (errno != EINTR) {
            box_perror("nanosleep");
            return 1;
        }
    }
    return 0;
}
