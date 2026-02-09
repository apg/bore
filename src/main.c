/*
 * main.c - CLI entry point for bore semantic code search
 */

#include "bore.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <getopt.h>

static void print_usage(void)
{
    fprintf(stderr,
        "Usage: bore [OPTIONS] PATTERN [PATH...]\n"
        "\n"
        "Semantic code search tool with grep-compatible output.\n"
        "\n"
        "Options:\n"
        "  -e, --exact        Exact match only (disable semantic expansion)\n"
        "  -i, --ignore-case  Case insensitive search\n"
        "  -v, --invert       Invert match (show non-matching lines)\n"
        "  -r, --recursive    Search directories recursively (default)\n"
        "\n"
        "Output control:\n"
        "  -c, --count        Show only count of matches per file\n"
        "  -l, --files        Show only filenames with matches\n"
        "  -n, --line-number  Show line numbers (default)\n"
        "  -h, --no-filename  Suppress filename prefix\n"
        "  -H, --with-filename Always show filename prefix\n"
        "  -q, --quiet        Quiet mode, only set exit code\n"
        "\n"
        "Context:\n"
        "  -A NUM             Show NUM lines after match\n"
        "  -B NUM             Show NUM lines before match\n"
        "  -C NUM             Show NUM lines of context (before and after)\n"
        "\n"
        "Indexing:\n"
        "  --index            Force reindex of files\n"
        "\n"
        "Other:\n"
        "  --help             Show this help\n"
        "  --version          Show version\n"
        "\n"
        "Exit codes:\n"
        "  0  Match found\n"
        "  1  No match found\n"
        "  2+ Error occurred\n"
        "\n"
        "Examples:\n"
        "  bore \"fetch user\" src/         Search for fetch/get/retrieve user\n"
        "  bore -e \"fetchUser\" .          Exact match only\n"
        "  bore -c \"delete\" lib/          Count matches per file\n"
        "  bore -C 3 \"auth\" src/auth/     Show 3 lines of context\n"
    );
}

static void print_version(void)
{
    printf("bore %s\n", BORE_VERSION);
}

static struct option long_options[] = {
    {"exact",         no_argument,       0, 'e'},
    {"ignore-case",   no_argument,       0, 'i'},
    {"invert",        no_argument,       0, 'v'},
    {"recursive",     no_argument,       0, 'r'},
    {"count",         no_argument,       0, 'c'},
    {"files",         no_argument,       0, 'l'},
    {"line-number",   no_argument,       0, 'n'},
    {"no-filename",   no_argument,       0, 'h'},
    {"with-filename", no_argument,       0, 'H'},
    {"quiet",         no_argument,       0, 'q'},
    {"index",         no_argument,       0, 'I'},
    {"help",          no_argument,       0, '?'},
    {"version",       no_argument,       0, 'V'},
    {0, 0, 0, 0}
};

int main(int argc, char **argv)
{
    bore_opts_t opts = {
        .line_numbers = true,   /* Default: show line numbers */
        .recursive = true,      /* Default: recursive search */
    };

    int opt;
    int option_index = 0;

    while ((opt = getopt_long(argc, argv, "eivrcln:hHqA:B:C:", long_options, &option_index)) != -1) {
        switch (opt) {
        case 'e':
            opts.exact_match = true;
            break;
        case 'i':
            opts.ignore_case = true;
            break;
        case 'v':
            opts.invert_match = true;
            break;
        case 'r':
            opts.recursive = true;
            break;
        case 'c':
            opts.count_only = true;
            break;
        case 'l':
            opts.files_only = true;
            break;
        case 'n':
            opts.line_numbers = true;
            break;
        case 'h':
            opts.no_filename = true;
            break;
        case 'H':
            opts.with_filename = true;
            break;
        case 'q':
            opts.quiet = true;
            break;
        case 'A':
            opts.after_context = atoi(optarg);
            break;
        case 'B':
            opts.before_context = atoi(optarg);
            break;
        case 'C':
            opts.before_context = atoi(optarg);
            opts.after_context = atoi(optarg);
            break;
        case 'I':
            opts.force_index = true;
            break;
        case 'V':
            print_version();
            return 0;
        case '?':
        default:
            print_usage();
            return opt == '?' ? 0 : BORE_EXIT_ERROR;
        }
    }

    /* Need at least a pattern */
    if (optind >= argc) {
        bore_error("missing search pattern");
        print_usage();
        return BORE_EXIT_ERROR;
    }

    const char *pattern = argv[optind++];

    /* Collect paths (default to current directory) */
    static const char *default_path = ".";
    const char **paths = NULL;
    int path_count;

    if (optind < argc) {
        path_count = argc - optind;
        paths = bore_malloc((size_t)path_count * sizeof(const char *));
        for (int i = 0; i < path_count; i++) {
            paths[i] = argv[optind + i];
        }
    } else {
        paths = &default_path;
        path_count = 1;
    }

    /* Multiple files means we show filenames by default */
    opts.multiple_files = (path_count > 1) || bore_is_directory(paths[0]);

    /* Initialize subsystems */
    bore_output_init(&opts);

    if (bore_search_init(&opts) != 0) {
        bore_error("failed to initialize search engine");
        return BORE_EXIT_ERROR;
    }

    /* Run the search */
    int result = bore_search(pattern, paths, path_count, &opts);

    /* Cleanup */
    bore_search_cleanup();
    if (paths != &default_path) {
        free((void *)paths);
    }

    return result;
}
