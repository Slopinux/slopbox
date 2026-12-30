/*
 * sort: stable line sorting with byte order, numeric keys, reverse and unique
 * (Stage 4 #5).
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "common.h"

struct line {
    const char *text;
    size_t length;
};

struct input {
    char *data;
    size_t length;
    size_t capacity;
};

struct sort_options {
    int numeric;
    int reverse;
    int unique;
};

/* Adds a file, and a newline if its last line has none. */
static int read_input(FILE *in, struct input *input)
{
    size_t start = input->length;

    for (;;) {
        ssize_t got;

        /* One byte stays free for the newline. */
        if (input->capacity - input->length < 2 &&
            box_grow(&input->data, &input->capacity) != 0)
            return -1;
        got = read(fileno(in), input->data + input->length,
                   input->capacity - input->length - 1);
        if (got < 0)
            return -1;
        if (got == 0)
            break;
        input->length += (size_t)got;
    }
    if (input->length > start && input->data[input->length - 1] != '\n')
        input->data[input->length++] = '\n';
    return 0;
}

/* The lines of the input, with room for as many again after them, or NULL. */
static struct line *split_lines(const struct input *input, size_t *count)
{
    const char *text = input->data;
    const char *end = input->data + input->length;
    struct line *items;

    *count = 0;
    for (size_t i = 0; i < input->length; i++)
        *count += text[i] == '\n';
    if (*count > (size_t)-1 / (2 * sizeof *items))
        return NULL;
    /* Short lines need far more here than in the input. */
    box_limit_memory(input->capacity, *count * 2 * sizeof *items);
    items = malloc(*count * 2 * sizeof *items);
    if (items == NULL)
        return NULL;
    for (size_t i = 0; i < *count; i++) {
        const char *newline = memchr(text, '\n', (size_t)(end - text));

        items[i].text = text;
        items[i].length = (size_t)(newline - text);
        text = newline + 1;
    }
    return items;
}

struct number {
    const char *integer;
    size_t integer_length;
    const char *fraction;
    size_t fraction_length;
    int negative;
    int zero;
};

static void parse_number(const struct line *line, struct number *number)
{
    const char *text = line->text;
    size_t length = line->length;
    size_t position = 0;
    size_t start;

    while (position < length &&
           (text[position] == ' ' || text[position] == '\t'))
        position++;
    if (position < length && (text[position] == '+' || text[position] == '-')) {
        number->negative = text[position] == '-';
        position++;
    } else {
        number->negative = 0;
    }
    start = position;
    while (position < length && text[position] >= '0' && text[position] <= '9')
        position++;
    while (start < position && text[start] == '0')
        start++;
    number->integer = text + start;
    number->integer_length = position - start;
    number->fraction = text + position;
    number->fraction_length = 0;
    if (position < length && text[position] == '.') {
        position++;
        number->fraction = text + position;
        while (position < length && text[position] >= '0' &&
               text[position] <= '9')
            position++;
        number->fraction_length = position - (size_t)(number->fraction - text);
    }
    number->zero = number->integer_length == 0;
    for (size_t i = 0; i < number->fraction_length; i++) {
        if (number->fraction[i] != '0') {
            number->zero = 0;
            break;
        }
    }
    if (number->zero)
        number->negative = 0;
}

static int compare_magnitude(const struct number *a, const struct number *b)
{
    size_t length;
    int result;

    if (a->integer_length != b->integer_length)
        return a->integer_length < b->integer_length ? -1 : 1;
    result = memcmp(a->integer, b->integer, a->integer_length);
    if (result != 0)
        return result < 0 ? -1 : 1;
    length = a->fraction_length > b->fraction_length ? a->fraction_length :
                                                       b->fraction_length;
    for (size_t i = 0; i < length; i++) {
        char left = i < a->fraction_length ? a->fraction[i] : '0';
        char right = i < b->fraction_length ? b->fraction[i] : '0';

        if (left != right)
            return left < right ? -1 : 1;
    }
    return 0;
}

static int compare_numeric(const struct line *left, const struct line *right)
{
    struct number a;
    struct number b;
    int result;

    parse_number(left, &a);
    parse_number(right, &b);
    if (a.negative != b.negative)
        return a.negative ? -1 : 1;
    result = compare_magnitude(&a, &b);
    return a.negative ? -result : result;
}

static int compare_lines(const struct line *left, const struct line *right,
                         const struct sort_options *options)
{
    size_t length;
    int result;

    if (options->numeric) {
        result = compare_numeric(left, right);
    } else {
        length = left->length < right->length ? left->length : right->length;
        result = memcmp(left->text, right->text, length);
        if (result != 0)
            result = result < 0 ? -1 : 1;
        else if (left->length != right->length)
            result = left->length < right->length ? -1 : 1;
        else
            result = 0;
    }
    return options->reverse ? -result : result;
}

static void merge(struct line *items, struct line *scratch, size_t left,
                  size_t middle, size_t right,
                  const struct sort_options *options)
{
    size_t i = left;
    size_t j = middle;
    size_t out = left;

    while (i < middle && j < right) {
        if (compare_lines(&items[j], &items[i], options) < 0)
            scratch[out++] = items[j++];
        else
            scratch[out++] = items[i++];
    }
    while (i < middle)
        scratch[out++] = items[i++];
    while (j < right)
        scratch[out++] = items[j++];
    memcpy(items + left, scratch + left, (right - left) * sizeof *items);
}

static void merge_sort(struct line *items, struct line *scratch, size_t left,
                       size_t right, const struct sort_options *options)
{
    size_t middle;

    if (right - left < 2)
        return;
    middle = left + (right - left) / 2;
    merge_sort(items, scratch, left, middle, options);
    merge_sort(items, scratch, middle, right, options);
    merge(items, scratch, left, middle, right, options);
}

/* Keeps the first of equal lines. Returns how many there are then. */
static size_t remove_duplicates(struct line *items, size_t count,
                                const struct sort_options *options)
{
    size_t out = 0;

    for (size_t i = 0; i < count; i++) {
        if (out == 0 || compare_lines(&items[out - 1], &items[i], options) != 0)
            items[out++] = items[i];
    }
    return out;
}

int cmd_sort(int argc, char **argv)
{
    struct sort_options options;
    struct input input = { NULL, 0, 0 };
    struct line *items;
    size_t count;
    int first = 1;
    int result = 0;

    (void)memset(&options, 0, sizeof options);
    while (first < argc) {
        const char *argument = argv[first];

        if (strcmp(argument, "--") == 0) {
            first++;
            break;
        }
        if (argument[0] != '-' || argument[1] == '\0')
            break;
        for (const char *p = argument + 1; *p != '\0'; p++) {
            if (*p == 'n')
                options.numeric = 1;
            else if (*p == 'r')
                options.reverse = 1;
            else if (*p == 'u')
                options.unique = 1;
            else
                return box_usage("[-n] [-r] [-u] [FILE...]");
        }
        first++;
    }
    if (first == argc) {
        static char *dash[] = { (char *)"sort", (char *)"-" };

        argv = dash;
        argc = 2;
        first = 1;
    }
    for (int i = first; i < argc; i++) {
        int close_it;
        FILE *in = box_open_input(argv[i], &close_it);

        if (in == NULL) {
            box_perror(argv[i]);
            free(input.data);
            return 1;
        }
        if (read_input(in, &input) != 0) {
            box_input_error(close_it ? argv[i] : "(standard input)", "the input");
            free(input.data);
            return 1;
        }
        if (close_it && fclose(in) != 0) {
            box_perror(argv[i]);
            free(input.data);
            return 1;
        }
    }
    if (input.length == 0) {
        free(input.data);
        return 0;
    }
    items = split_lines(&input, &count);
    if (items == NULL) {
        box_error("the input is too large for the memory");
        free(input.data);
        return 1;
    }
    merge_sort(items, items + count, 0, count, &options);
    if (options.unique)
        count = remove_duplicates(items, count, &options);
    for (size_t i = 0; i < count; i++) {
        /* With its newline, which is there for every line. */
        if (fwrite(items[i].text, 1, items[i].length + 1, stdout) != items[i].length + 1) {
            box_write_error();
            result = 1;
            break;
        }
    }
    free(items);
    free(input.data);
    return result;
}
