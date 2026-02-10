/*
 * output.c - grep-compatible output formatting
 */

#include "bore.h"
#include <stdio.h>
#include <string.h>
#include <unistd.h>

/* ANSI colors */
static bool use_colors = false;

#define COLOR_RESET   "\033[0m"
#define COLOR_FILE    "\033[35m"   /* Magenta */
#define COLOR_LINE    "\033[32m"   /* Green */
#define COLOR_SEP     "\033[36m"   /* Cyan */
#define COLOR_MATCH   "\033[1;31m" /* Bold Red */

void bore_output_init(bore_opts_t *opts)
{
    (void)opts;
    /* Enable colors if stdout is a terminal */
    use_colors = isatty(STDOUT_FILENO);
}

/* Color for scope display */
#define COLOR_SCOPE   "\033[33m"   /* Yellow */

void bore_print_match(const char *filename, int line_num, const char *line,
                      const bore_opts_t *opts, bool is_context)
{
    bore_print_match_with_scope(filename, line_num, line, NULL, opts, is_context);
}

void bore_print_match_with_scope(const char *filename, int line_num, const char *line,
                                  const char *scope, const bore_opts_t *opts, bool is_context)
{
    char sep = is_context ? '-' : ':';

    if (use_colors) {
        /* Colored output */
        if (!opts->no_filename && (opts->with_filename || opts->multiple_files)) {
            printf("%s%s%s%s%c%s",
                   COLOR_FILE, filename, COLOR_RESET,
                   COLOR_SEP, sep, COLOR_RESET);
        }
        if (opts->line_numbers) {
            printf("%s%d%s%s%c%s",
                   COLOR_LINE, line_num, COLOR_RESET,
                   COLOR_SEP, sep, COLOR_RESET);
        }
        if (scope && opts->show_scope && !is_context) {
            printf("%s[%s]%s%s%c%s",
                   COLOR_SCOPE, scope, COLOR_RESET,
                   COLOR_SEP, sep, COLOR_RESET);
        }
        printf("%s\n", line);
    } else {
        /* Plain output */
        if (!opts->no_filename && (opts->with_filename || opts->multiple_files)) {
            printf("%s%c", filename, sep);
        }
        if (opts->line_numbers) {
            printf("%d%c", line_num, sep);
        }
        if (scope && opts->show_scope && !is_context) {
            printf("[%s]%c", scope, sep);
        }
        printf("%s\n", line);
    }
}

void bore_print_count(const char *filename, int count, const bore_opts_t *opts)
{
    if (use_colors) {
        if (!opts->no_filename && (opts->with_filename || opts->multiple_files)) {
            printf("%s%s%s%s:%s%d\n",
                   COLOR_FILE, filename, COLOR_RESET,
                   COLOR_SEP, COLOR_RESET, count);
        } else {
            printf("%d\n", count);
        }
    } else {
        if (!opts->no_filename && (opts->with_filename || opts->multiple_files)) {
            printf("%s:%d\n", filename, count);
        } else {
            printf("%d\n", count);
        }
    }
}

void bore_print_filename(const char *filename)
{
    if (use_colors) {
        printf("%s%s%s\n", COLOR_FILE, filename, COLOR_RESET);
    } else {
        printf("%s\n", filename);
    }
}

void bore_print_separator(void)
{
    if (use_colors) {
        printf("%s--%s\n", COLOR_SEP, COLOR_RESET);
    } else {
        printf("--\n");
    }
}
