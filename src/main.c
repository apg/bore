/*
 * main.c - CLI entry point for bore semantic code search
 */

#include "bore.h"
#include "symbols.h"
#include "dataflow.h"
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
        "Code analysis:\n"
        "  --def              Show only definitions (functions, classes, etc.)\n"
        "  --ref              Show only references/usages\n"
        "  --scope            Show enclosing function/class context\n"
        "\n"
        "Symbol graph (relationships):\n"
        "  --build            Build/update symbol index\n"
        "  --callers=FUNC     Show what calls this function\n"
        "  --calls=FUNC       Show what this function calls\n"
        "  --imports          Show import dependencies for files\n"
        "  --imported-by=MOD  Show what imports this module\n"
        "  --hierarchy        Show module/class structure\n"
        "\n"
        "Data flow analysis:\n"
        "  --from=VAR@FILE:LINE  Where does this value come from?\n"
        "  --to=VAR@FILE:LINE    Where does this value go?\n"
        "  --taint               Find external input -> output paths\n"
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
        "  bore --def \"UserService\" src/  Find where UserService is defined\n"
        "  bore --ref \"validate\" src/     Find usages of validate\n"
        "  bore --scope \"error\" src/      Show function context for matches\n"
    );
}

static void print_version(void)
{
    printf("bore %s\n", BORE_VERSION);
}

/* Long option codes for options without short equivalents */
enum {
    OPT_DEF = 256,
    OPT_REF,
    OPT_SCOPE,
    OPT_BUILD,
    OPT_CALLERS,
    OPT_CALLS,
    OPT_IMPORTS,
    OPT_IMPORTED_BY,
    OPT_HIERARCHY,
    OPT_FROM,
    OPT_TO,
    OPT_TAINT
};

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
    {"def",           no_argument,       0, OPT_DEF},
    {"ref",           no_argument,       0, OPT_REF},
    {"scope",         no_argument,       0, OPT_SCOPE},
    {"build",         no_argument,       0, OPT_BUILD},
    {"callers",       required_argument, 0, OPT_CALLERS},
    {"calls",         required_argument, 0, OPT_CALLS},
    {"imports",       no_argument,       0, OPT_IMPORTS},
    {"imported-by",   required_argument, 0, OPT_IMPORTED_BY},
    {"hierarchy",     no_argument,       0, OPT_HIERARCHY},
    {"from",          required_argument, 0, OPT_FROM},
    {"to",            required_argument, 0, OPT_TO},
    {"taint",         no_argument,       0, OPT_TAINT},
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
        case OPT_DEF:
            opts.defs_only = true;
            break;
        case OPT_REF:
            opts.refs_only = true;
            break;
        case OPT_SCOPE:
            opts.show_scope = true;
            break;
        case OPT_BUILD:
            opts.build_index = true;
            break;
        case OPT_CALLERS:
            opts.callers = optarg;
            break;
        case OPT_CALLS:
            opts.calls = optarg;
            break;
        case OPT_IMPORTS:
            opts.show_imports = true;
            break;
        case OPT_IMPORTED_BY:
            opts.imported_by = optarg;
            break;
        case OPT_HIERARCHY:
            opts.show_hierarchy = true;
            break;
        case OPT_FROM:
            opts.flow_from = optarg;
            break;
        case OPT_TO:
            opts.flow_to = optarg;
            break;
        case OPT_TAINT:
            opts.taint_analysis = true;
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

    /* Collect paths (default to current directory) */
    static const char *default_path = ".";
    const char **paths = NULL;
    int path_count;
    const char *pattern = NULL;

    /* Check if we have a symbol graph command */
    bool is_symbol_cmd = opts.build_index || opts.callers || opts.calls ||
                         opts.show_imports || opts.imported_by || opts.show_hierarchy;

    if (is_symbol_cmd) {
        /* Symbol graph commands: path is optional, no pattern required */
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

        /* Handle symbol graph commands */
        int result = BORE_EXIT_MATCH;
        bore_symbol_index_t *idx = NULL;

        if (opts.build_index) {
            /* Build new index */
            idx = bore_index_new();
            for (int i = 0; i < path_count; i++) {
                if (bore_index_build(idx, paths[i], true) != 0) {
                    bore_warn("failed to index '%s'", paths[i]);
                }
            }
            if (bore_index_save(idx, paths[0]) != 0) {
                bore_error("failed to save index");
                result = BORE_EXIT_ERROR;
            } else {
                printf("Index built: %d symbols, %d calls, %d imports\n",
                       idx->symbol_count, idx->call_edge_count, idx->import_edge_count);
            }
        } else {
            /* Load existing index */
            idx = bore_index_load(paths[0]);
            if (!idx) {
                bore_error("no index found. Run 'bore --build' first");
                if (paths != &default_path) free((void *)paths);
                return BORE_EXIT_ERROR;
            }
        }

        if (opts.callers && idx) {
            int count;
            bore_call_edge_t **edges = bore_index_callers(idx, opts.callers, &count);
            if (count == 0) {
                printf("No callers found for '%s'\n", opts.callers);
                result = BORE_EXIT_NO_MATCH;
            } else {
                printf("Callers of '%s':\n", opts.callers);
                for (int i = 0; i < count; i++) {
                    printf("  %s:%d: %s()\n",
                           edges[i]->file_path, edges[i]->line, edges[i]->caller->name);
                }
                free(edges);
            }
        }

        if (opts.calls && idx) {
            int count;
            bore_call_edge_t **edges = bore_index_calls(idx, opts.calls, &count);
            if (count == 0) {
                printf("No calls found from '%s'\n", opts.calls);
                result = BORE_EXIT_NO_MATCH;
            } else {
                printf("'%s' calls:\n", opts.calls);
                for (int i = 0; i < count; i++) {
                    printf("  %s:%d: %s()\n",
                           edges[i]->file_path, edges[i]->line, edges[i]->callee->name);
                }
                free(edges);
            }
        }

        if (opts.imported_by && idx) {
            int count;
            bore_import_edge_t **edges = bore_index_imported_by(idx, opts.imported_by, &count);
            if (count == 0) {
                printf("No files import '%s'\n", opts.imported_by);
                result = BORE_EXIT_NO_MATCH;
            } else {
                printf("'%s' is imported by:\n", opts.imported_by);
                for (int i = 0; i < count; i++) {
                    printf("  %s:%d\n", edges[i]->importer_path, edges[i]->line);
                }
                free(edges);
            }
        }

        if (opts.show_imports && idx) {
            if (idx->import_edge_count == 0) {
                printf("No imports found\n");
                result = BORE_EXIT_NO_MATCH;
            } else {
                /* Print imports grouped by file */
                const char *cur_file = NULL;
                for (bore_import_edge_t *e = idx->import_edges; e; e = e->next) {
                    if (!cur_file || strcmp(cur_file, e->importer_path) != 0) {
                        if (cur_file) printf("\n");
                        printf("%s\n", e->importer_path);
                        cur_file = e->importer_path;
                    }
                    printf("  %d: %s\n", e->line, e->imported_name);
                }
                printf("\n");
            }
        }

        if (opts.show_hierarchy && idx) {
            /* Check if any paths are files (not directories) - use as filters */
            const char **filters = NULL;
            int filter_count = 0;
            for (int i = 0; i < path_count; i++) {
                if (!bore_is_directory(paths[i])) {
                    if (!filters) {
                        filters = bore_malloc((size_t)path_count * sizeof(*filters));
                    }
                    filters[filter_count++] = paths[i];
                }
            }
            bore_index_print_hierarchy_filtered(idx, stdout, filters, filter_count);
            free(filters);
        }

        bore_index_free(idx);
        if (paths != &default_path) free((void *)paths);
        return result;
    }

    /* Check for data flow commands */
    bool is_flow_cmd = opts.flow_from || opts.flow_to || opts.taint_analysis;

    if (is_flow_cmd) {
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

        int result = BORE_EXIT_MATCH;

        if (opts.flow_from) {
            /* Parse VAR@FILE:LINE */
            char *spec = bore_strdup(opts.flow_from);
            char *at = strchr(spec, '@');
            if (!at) {
                bore_error("Invalid --from format. Use: VAR@FILE:LINE");
                free(spec);
                if (paths != &default_path) free((void *)paths);
                return BORE_EXIT_ERROR;
            }
            *at = '\0';
            char *var = spec;
            char *file = at + 1;
            char *colon = strrchr(file, ':');
            int line = 0;
            if (colon) {
                *colon = '\0';
                line = atoi(colon + 1);
            }

            bore_flow_result_t *res = bore_flow_analyze_from(file, line, var);
            if (res) {
                bore_flow_print_result(res, stdout);
                bore_flow_free_result(res);
            } else {
                printf("No data flow found for '%s'\n", var);
                result = BORE_EXIT_NO_MATCH;
            }
            free(spec);
        }

        if (opts.flow_to) {
            /* Parse VAR@FILE:LINE */
            char *spec = bore_strdup(opts.flow_to);
            char *at = strchr(spec, '@');
            if (!at) {
                bore_error("Invalid --to format. Use: VAR@FILE:LINE");
                free(spec);
                if (paths != &default_path) free((void *)paths);
                return BORE_EXIT_ERROR;
            }
            *at = '\0';
            char *var = spec;
            char *file = at + 1;
            char *colon = strrchr(file, ':');
            int line = 0;
            if (colon) {
                *colon = '\0';
                line = atoi(colon + 1);
            }

            bore_flow_result_t *res = bore_flow_analyze_to(file, line, var);
            if (res) {
                bore_flow_print_result(res, stdout);
                bore_flow_free_result(res);
            } else {
                printf("No usages found for '%s'\n", var);
                result = BORE_EXIT_NO_MATCH;
            }
            free(spec);
        }

        if (opts.taint_analysis) {
            for (int i = 0; i < path_count; i++) {
                bore_taint_path_t *taint = bore_flow_find_taint(paths[i]);
                if (taint) {
                    bore_flow_print_taint(taint, stdout);
                    bore_flow_free_taint(taint);
                } else {
                    printf("No taint paths found in %s\n", paths[i]);
                }
            }
        }

        if (paths != &default_path) free((void *)paths);
        return result;
    }

    /* Normal search: need at least a pattern */
    if (optind >= argc) {
        bore_error("missing search pattern");
        print_usage();
        return BORE_EXIT_ERROR;
    }

    pattern = argv[optind++];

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
