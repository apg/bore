/*
 * search.c - Core search engine for bore
 *
 * Features:
 * - Lazy expansion: only expand terms that don't find exact matches
 * - Stopword filtering: common terms don't get expanded
 * - Score threshold: filter out low-quality matches
 * - Direct file scanning (no index)
 * - Definition/reference detection
 * - Scope extraction
 */

#include "bore.h"
#include "patterns.h"
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <dirent.h>
#include <signal.h>

/* Global state */
static bore_opts_t *g_opts = NULL;
static int g_total_matches = 0;
static volatile sig_atomic_t g_interrupted = 0;

/* Signal handler for graceful Ctrl-C */
static void sigint_handler(int sig)
{
    (void)sig;
    g_interrupted = 1;
}

/* File extensions to search by default */
static const char *searchable_extensions[] = {
    ".c", ".h", ".cc", ".cpp", ".cxx", ".hpp", ".hxx",
    ".java", ".scala", ".kt", ".kts",
    ".go",
    ".rs",
    ".py", ".pyi",
    ".js", ".jsx", ".ts", ".tsx", ".mjs", ".cjs",
    ".rb",
    ".php",
    ".cs",
    ".swift",
    ".m", ".mm",
    ".lua",
    ".pl", ".pm",
    ".sh", ".bash", ".zsh",
    ".sql",
    ".html", ".htm", ".xml", ".xhtml",
    ".css", ".scss", ".sass", ".less",
    ".json", ".yaml", ".yml", ".toml",
    ".md", ".markdown", ".txt", ".rst",
    ".vim", ".el", ".lisp", ".clj", ".cljs",
    ".hs", ".ml", ".mli", ".ex", ".exs",
    ".erl", ".hrl",
    ".r", ".R",
    ".jl",
    ".zig", ".nim", ".v",
    NULL
};

/* Check if file has searchable extension */
static bool is_searchable_file(const char *path)
{
    const char *dot = strrchr(path, '.');
    if (!dot) return false;

    for (const char **ext = searchable_extensions; *ext; ext++) {
        if (strcmp(dot, *ext) == 0)
            return true;
    }
    return false;
}

/* Directories to skip during search */
static const char *skip_dirs[] = {
    /* Version control */
    ".git", ".hg", ".svn", ".bzr", "_darcs", ".fossil",
    "CVS", ".cvs", "RCS",

    /* Build outputs */
    "build", "builds", "_build",
    "out", "output", "outputs",
    "dist", "dists",
    "target",           /* Rust, Maven */
    "bin", "obj",       /* .NET */
    "Debug", "Release", /* Visual Studio */
    "cmake-build-debug", "cmake-build-release",

    /* Dependencies */
    "node_modules",
    "bower_components",
    "jspm_packages",
    "vendor",           /* Go, PHP, Ruby */
    "vendors",
    "third_party",
    "third-party",
    "external",
    "externals",
    "deps",             /* Elixir, Erlang */
    "packages",         /* NuGet */
    "Pods",             /* CocoaPods */
    "Carthage",

    /* Virtual environments */
    "venv", ".venv",
    "env", ".env",
    "virtualenv",
    ".virtualenv",
    "conda-env",
    ".conda",

    /* Caches */
    "__pycache__",
    ".pytest_cache",
    ".mypy_cache",
    ".ruff_cache",
    ".cache",
    ".parcel-cache",
    ".next",            /* Next.js */
    ".nuxt",            /* Nuxt.js */
    ".turbo",           /* Turborepo */

    /* IDE/Editor */
    ".idea",
    ".vscode",
    ".vs",
    ".eclipse",
    ".settings",
    "nbproject",        /* NetBeans */

    /* Coverage/Testing */
    "coverage",
    ".coverage",
    "htmlcov",
    ".nyc_output",
    ".tox",

    /* Documentation builds */
    "_site",            /* Jekyll */
    "site",             /* MkDocs default */
    "public",           /* Hugo, some static site generators */
    ".docusaurus",

    /* Misc */
    "tmp", "temp",
    "logs", "log",
    ".terraform",
    ".serverless",
    "cdk.out",          /* AWS CDK */
    ".bore",            /* Our own index dir */

    NULL
};

/* Should we skip this directory? */
static bool should_skip_dir(const char *name)
{
    /* Skip all hidden directories */
    if (name[0] == '.') return true;

    for (const char **dir = skip_dirs; *dir; dir++) {
        if (strcmp(name, *dir) == 0)
            return true;
    }
    return false;
}

/* Previous SIGINT handler to restore on cleanup */
static void (*g_prev_sigint_handler)(int) = NULL;

int bore_search_init(bore_opts_t *opts)
{
    g_opts = opts;
    g_total_matches = 0;
    g_interrupted = 0;

    /* Install signal handler for graceful Ctrl-C */
    g_prev_sigint_handler = signal(SIGINT, sigint_handler);

    /* Initialize semantic lookup tables */
    if (!opts->exact_match) {
        bore_addendum_init();
        bore_wordnet_init();
    }

    return 0;
}

void bore_search_cleanup(void)
{
    /* Restore previous signal handler */
    if (g_prev_sigint_handler != SIG_ERR) {
        signal(SIGINT, g_prev_sigint_handler);
        g_prev_sigint_handler = NULL;
    }

    if (g_opts && !g_opts->exact_match) {
        bore_addendum_cleanup();
        bore_wordnet_cleanup();
    }

    g_opts = NULL;
}

/*
 * Parse query string into search query.
 * Initially only adds the original terms - expansion happens lazily.
 */
bore_query_t *bore_parse_query(const char *query, const bore_opts_t *opts)
{
    bore_query_t *q = bore_calloc(1, sizeof(bore_query_t));
    q->original = bore_strdup(query);

    /* Split query into terms (space-separated) */
    char *qcopy = bore_strdup(query);
    char *terms[BORE_MAX_TERMS];
    int term_count = 0;

    char *saveptr;
    char *tok = strtok_r(qcopy, " \t", &saveptr);
    while (tok && term_count < BORE_MAX_TERMS) {
        terms[term_count++] = tok;
        tok = strtok_r(NULL, " \t", &saveptr);
    }

    q->term_count = term_count;
    q->expansions = bore_calloc((size_t)term_count, sizeof(bore_expansion_t));

    for (int i = 0; i < term_count; i++) {
        bore_expansion_t *exp = &q->expansions[i];

        if (opts->exact_match) {
            /* Exact match: don't split identifier, use as-is */
            char *word = bore_strdup(terms[i]);
            if (opts->ignore_case) {
                bore_str_tolower(word);
            }
            exp->terms[exp->count++] = word;
        } else {
            /* Split the term itself (handle camelCase etc.) */
            char *split_words[BORE_MAX_TERMS];
            int split_count = bore_split_identifier(terms[i], split_words, BORE_MAX_TERMS);

            /* Add each split word as an original term */
            for (int j = 0; j < split_count && exp->count < BORE_MAX_SYNONYMS; j++) {
                char *word = split_words[j];
                if (opts->ignore_case) {
                    bore_str_tolower(word);
                }
                exp->terms[exp->count++] = bore_strdup(word);
                free(word);
            }
        }

        exp->is_original = true;
    }

    free(qcopy);
    return q;
}

/*
 * Expand a single term with synonyms.
 * Called lazily when exact match not found.
 */
static void expand_term(bore_expansion_t *exp, const char *word, const bore_opts_t *opts)
{
    if (opts->exact_match) return;
    if (bore_should_skip_expansion(word)) return;
    if (exp->count >= BORE_MAX_SYNONYMS) return;

    const char *synonyms[BORE_MAX_SYNONYMS];
    int nsyn;

    /* Try addendum first (programmer terms - more relevant) */
    nsyn = bore_addendum_lookup(word, synonyms, BORE_MAX_SYNONYMS - exp->count);
    for (int k = 0; k < nsyn && exp->count < BORE_MAX_SYNONYMS; k++) {
        /* Don't add duplicates */
        bool dup = false;
        for (int m = 0; m < exp->count; m++) {
            if (bore_str_eq_nocase(exp->terms[m], synonyms[k])) {
                dup = true;
                break;
            }
        }
        if (!dup) {
            exp->terms[exp->count++] = bore_strdup(synonyms[k]);
        }
    }

    /* Then WordNet (if still room) */
    if (exp->count < BORE_MAX_SYNONYMS) {
        nsyn = bore_wordnet_lookup(word, synonyms, BORE_MAX_SYNONYMS - exp->count);
        for (int k = 0; k < nsyn && exp->count < BORE_MAX_SYNONYMS; k++) {
            bool dup = false;
            for (int m = 0; m < exp->count; m++) {
                if (bore_str_eq_nocase(exp->terms[m], synonyms[k])) {
                    dup = true;
                    break;
                }
            }
            if (!dup) {
                exp->terms[exp->count++] = bore_strdup(synonyms[k]);
            }
        }
    }
}

void bore_free_query(bore_query_t *q)
{
    if (!q) return;

    free(q->original);

    for (int i = 0; i < q->term_count; i++) {
        for (int j = 0; j < q->expansions[i].count; j++) {
            free(q->expansions[i].terms[j]);
        }
    }
    free(q->expansions);
    free(q);
}

/* Proximity scoring thresholds */
#define BORE_PROXIMITY_CLOSE    20   /* Characters for close proximity */
#define BORE_PROXIMITY_MEDIUM   50   /* Characters for medium proximity */
#define BORE_SCORE_PROX_CLOSE   50   /* Bonus for close proximity */
#define BORE_SCORE_PROX_MEDIUM  20   /* Bonus for medium proximity */

/* Token with position information */
typedef struct {
    char *text;
    int start_pos;   /* Character position in line */
    int end_pos;
} bore_token_t;

/*
 * Check if a line matches any of the expanded terms.
 * Returns match score (0 = no match, higher = better).
 *
 * Scoring:
 * - BORE_SCORE_EXACT (100): exact original term match
 * - BORE_SCORE_ABBREV (50): abbreviation match (first few synonyms from addendum)
 * - BORE_SCORE_SYNONYM (20): close synonym
 * - BORE_SCORE_DISTANT (5): distant synonym
 * - Proximity bonus: +50 for terms within 20 chars, +20 for within 50 chars
 */
static int line_matches(const char *line, bore_query_t *query,
                        const bore_opts_t *opts, bool *found_exact)
{
    char *linecopy = bore_strdup(line);
    bore_token_t tokens[BORE_MAX_TOKENS];
    int token_count = 0;

    /* Tokenize line with position tracking */
    const char *base = linecopy;
    const char *p = linecopy;
    while (*p && token_count < BORE_MAX_TOKENS) {
        while (*p && !isalnum((unsigned char)*p)) p++;
        if (!*p) break;

        const char *start = p;
        while (*p && (isalnum((unsigned char)*p) || *p == '_')) p++;

        size_t len = (size_t)(p - start);
        if (len > 0 && len < BORE_MAX_WORD) {
            tokens[token_count].text = bore_strndup(start, len);
            tokens[token_count].start_pos = (int)(start - base);
            tokens[token_count].end_pos = (int)(p - base);
            token_count++;
        }
    }

    double score = 0.0;
    int terms_matched = 0;
    *found_exact = true;  /* Assume exact until proven otherwise */

    /* Track match positions for proximity scoring */
    int match_positions[BORE_MAX_TERMS];
    for (int i = 0; i < BORE_MAX_TERMS; i++) {
        match_positions[i] = -1;
    }

    for (int i = 0; i < query->term_count; i++) {
        const bore_expansion_t *exp = &query->expansions[i];
        bool term_matched = false;
        bool exact_for_this_term = false;
        double term_score = 0.0;
        int best_match_pos = -1;

        for (int w = 0; w < token_count && !term_matched; w++) {
            if (opts->exact_match) {
                /* Exact match: compare against unsplit token */
                for (int t = 0; t < exp->count; t++) {
                    bool match;
                    if (opts->ignore_case) {
                        match = bore_str_eq_nocase(tokens[w].text, exp->terms[t]);
                    } else {
                        match = (strcmp(tokens[w].text, exp->terms[t]) == 0);
                    }

                    if (match) {
                        term_matched = true;
                        best_match_pos = tokens[w].start_pos;
                        term_score = BORE_SCORE_EXACT;
                        exact_for_this_term = true;
                        break;
                    }
                }
            } else {
                /* Semantic match: split token and compare parts */
                char *parts[BORE_MAX_TERMS];
                int part_count = bore_split_identifier(tokens[w].text, parts, BORE_MAX_TERMS);

                for (int pi = 0; pi < part_count && !term_matched; pi++) {
                    for (int t = 0; t < exp->count; t++) {
                        bool match;
                        if (opts->ignore_case) {
                            match = bore_str_eq_nocase(parts[pi], exp->terms[t]);
                        } else {
                            match = (strcmp(parts[pi], exp->terms[t]) == 0);
                        }

                        if (match) {
                            term_matched = true;
                            best_match_pos = tokens[w].start_pos;

                            /* Determine score based on which term matched */
                            if (t == 0) {
                                /* Original term - exact match */
                                term_score = BORE_SCORE_EXACT;
                                exact_for_this_term = true;
                            } else if (t < 3) {
                                /* First few synonyms (likely abbreviations) */
                                term_score = BORE_SCORE_ABBREV;
                            } else if (t < 6) {
                                /* Close synonyms */
                                term_score = BORE_SCORE_SYNONYM;
                            } else {
                                /* Distant synonyms */
                                term_score = BORE_SCORE_DISTANT;
                            }
                            break;
                        }
                    }
                }

                bore_free_words(parts, part_count);
            }
        }

        if (term_matched) {
            terms_matched++;
            score += term_score;
            match_positions[i] = best_match_pos;
        }

        if (!exact_for_this_term) {
            *found_exact = false;
        }
    }

    /* Calculate proximity bonus for multi-term queries */
    if (terms_matched >= 2 && query->term_count >= 2) {
        double proximity_bonus = 0.0;
        int proximity_pairs = 0;

        for (int i = 0; i < query->term_count; i++) {
            if (match_positions[i] < 0) continue;
            for (int j = i + 1; j < query->term_count; j++) {
                if (match_positions[j] < 0) continue;

                int distance = match_positions[i] - match_positions[j];
                if (distance < 0) distance = -distance;

                if (distance <= BORE_PROXIMITY_CLOSE) {
                    proximity_bonus += BORE_SCORE_PROX_CLOSE;
                } else if (distance <= BORE_PROXIMITY_MEDIUM) {
                    proximity_bonus += BORE_SCORE_PROX_MEDIUM;
                }
                proximity_pairs++;
            }
        }

        /* Average the proximity bonus if we have multiple pairs */
        if (proximity_pairs > 0) {
            score += proximity_bonus / proximity_pairs;
        }
    }

    /* Free allocated tokens */
    for (int i = 0; i < token_count; i++) {
        free(tokens[i].text);
    }
    free(linecopy);

    /* All query terms must match */
    if (terms_matched < query->term_count) {
        return 0;
    }

    return (int)score;
}

/*
 * Read specific lines from a file for output.
 * Returns array of line contents (caller must free).
 */
static char **read_lines_for_output(const char *path, int max_line)
{
    FILE *f = fopen(path, "r");
    if (!f) return NULL;

    char **lines = bore_calloc((size_t)(max_line + 1), sizeof(char *));
    char linebuf[BORE_MAX_LINE];
    int line_num = 1;

    while (line_num <= max_line && fgets(linebuf, sizeof(linebuf), f)) {
        size_t len = strlen(linebuf);
        if (len > 0 && linebuf[len-1] == '\n') {
            linebuf[len-1] = '\0';
            len--;
        }
        if (len > 0 && linebuf[len-1] == '\r') {
            linebuf[len-1] = '\0';
        }
        lines[line_num] = bore_strdup(linebuf);
        line_num++;
    }

    fclose(f);
    return lines;
}

/*
 * Get the primary search term for definition/reference detection.
 * Returns the first space-separated term from the original query.
 * The returned string is allocated and must be freed by the caller.
 */
static char *get_primary_term(bore_query_t *query)
{
    if (!query || !query->original) {
        return NULL;
    }

    /* Skip leading whitespace */
    const char *p = query->original;
    while (*p == ' ' || *p == '\t') p++;
    if (!*p) return NULL;

    /* Find end of first term */
    const char *start = p;
    while (*p && *p != ' ' && *p != '\t') p++;

    return bore_strndup(start, (size_t)(p - start));
}

/*
 * Search a single file.
 * Returns number of matches found.
 */
int bore_search_file(const char *path, bore_query_t *query, const bore_opts_t *opts)
{
    /* Check for interrupt */
    if (g_interrupted) {
        return 0;
    }

    FILE *f = fopen(path, "r");
    if (!f) {
        if (!opts->quiet) {
            bore_warn("cannot open '%s'", path);
        }
        return 0;
    }

    /* Detect language for definition/reference detection */
    bore_lang_t lang = bore_detect_language(path);
    char *primary_term = get_primary_term(query);

    /* Read file and search line by line */
    int line_cap = 256;
    int *line_scores = bore_calloc((size_t)line_cap, sizeof(int));
    bore_match_type_t *match_types = NULL;

    /* Allocate match type tracking if needed */
    if (opts->defs_only || opts->refs_only) {
        match_types = bore_calloc((size_t)line_cap, sizeof(bore_match_type_t));
    }

    int max_line = 0;
    bool any_exact_match = false;

    char linebuf[BORE_MAX_LINE];
    while (fgets(linebuf, sizeof(linebuf), f)) {
        max_line++;
        if (max_line >= line_cap) {
            line_cap *= 2;
            line_scores = bore_realloc(line_scores, (size_t)line_cap * sizeof(int));
            memset(line_scores + max_line, 0, (size_t)(line_cap - max_line) * sizeof(int));
            if (match_types) {
                match_types = bore_realloc(match_types, (size_t)line_cap * sizeof(bore_match_type_t));
                memset(match_types + max_line, 0, (size_t)(line_cap - max_line) * sizeof(bore_match_type_t));
            }
        }

        size_t len = strlen(linebuf);
        if (len > 0 && linebuf[len-1] == '\n') linebuf[len-1] = '\0';

        bool found_exact;
        line_scores[max_line] = line_matches(linebuf, query, opts, &found_exact);
        if (line_scores[max_line] > 0 && found_exact) {
            any_exact_match = true;
        }

        /* Check if this is a definition or reference */
        if (match_types && line_scores[max_line] > 0 && primary_term) {
            match_types[max_line] = bore_check_definition(linebuf, primary_term,
                                                           lang, opts->ignore_case);
        }
    }
    fclose(f);

    /* Lazy expansion if no exact matches */
    if (!any_exact_match && !opts->exact_match) {
        for (int i = 0; i < query->term_count; i++) {
            bore_expansion_t *exp = &query->expansions[i];
            if (exp->count > 0) {
                expand_term(exp, exp->terms[0], opts);
            }
        }
        /* Re-read and re-score */
        f = fopen(path, "r");
        if (f) {
            int line_num = 0;
            while (fgets(linebuf, sizeof(linebuf), f)) {
                line_num++;
                if (line_num <= max_line) {
                    bool found_exact;
                    size_t len = strlen(linebuf);
                    if (len > 0 && linebuf[len-1] == '\n') linebuf[len-1] = '\0';

                    line_scores[line_num] = line_matches(linebuf, query, opts, &found_exact);

                    /* Update match type */
                    if (match_types && line_scores[line_num] > 0 && primary_term) {
                        match_types[line_num] = bore_check_definition(linebuf, primary_term,
                                                                       lang, opts->ignore_case);
                    }
                }
            }
            fclose(f);
        }
    }

    /* Handle invert match */
    if (opts->invert_match) {
        for (int i = 1; i <= max_line; i++) {
            line_scores[i] = line_scores[i] ? 0 : 1;
        }
    }

    /* Apply score threshold and def/ref filtering */
    int match_count = 0;
    for (int i = 1; i <= max_line; i++) {
        if (line_scores[i] >= BORE_SCORE_THRESHOLD) {
            /* Apply definition/reference filter */
            if (opts->defs_only && match_types) {
                if (match_types[i] != BORE_MATCH_DEFINITION) {
                    line_scores[i] = 0;
                    continue;
                }
            }
            if (opts->refs_only && match_types) {
                if (match_types[i] != BORE_MATCH_REFERENCE) {
                    line_scores[i] = 0;
                    continue;
                }
            }
            match_count++;
        } else {
            line_scores[i] = 0;
        }
    }

    if (match_count == 0) {
        free(line_scores);
        free(match_types);
        free(primary_term);
        return 0;
    }

    g_total_matches += match_count;

    /* Output based on options */
    if (opts->quiet) {
        /* No output */
    } else if (opts->files_only) {
        bore_print_filename(path);
    } else if (opts->count_only) {
        bore_print_count(path, match_count, opts);
    } else {
        /* Need to read file content for output */
        char **lines = read_lines_for_output(path, max_line);
        if (!lines) {
            free(line_scores);
            free(match_types);
            free(primary_term);
            return match_count;
        }

        /* Print matching lines with context */
        bool need_separator = false;
        int last_printed = -100;

        for (int i = 1; i <= max_line; i++) {
            if (line_scores[i] > 0) {
                int start = i - opts->before_context;
                int end = i + opts->after_context;
                if (start < 1) start = 1;
                if (end > max_line) end = max_line;

                if (need_separator && start > last_printed + 1) {
                    bore_print_separator();
                }
                need_separator = (opts->before_context > 0 || opts->after_context > 0);

                /* Extract scope if requested */
                char *scope = NULL;
                if (opts->show_scope) {
                    scope = bore_extract_scope(lines, max_line, i, lang);
                }

                for (int j = start; j <= end; j++) {
                    if (j > last_printed && lines[j]) {
                        bool is_match = (line_scores[j] > 0);
                        bore_print_match_with_scope(path, j, lines[j], scope, opts, !is_match);
                        last_printed = j;
                    }
                }

                free(scope);
            }
        }

        /* Cleanup lines */
        for (int i = 1; i <= max_line; i++) {
            free(lines[i]);
        }
        free(lines);
    }

    free(line_scores);
    free(match_types);
    free(primary_term);
    return match_count;
}

/*
 * Search directory recursively.
 */
int bore_search_dir(const char *path, bore_query_t *query, const bore_opts_t *opts)
{
    /* Check for interrupt */
    if (g_interrupted) {
        return 0;
    }

    DIR *dir = opendir(path);
    if (!dir) {
        if (!opts->quiet) {
            bore_warn("cannot open directory '%s'", path);
        }
        return 0;
    }

    int total = 0;
    const struct dirent *entry;

    while ((entry = readdir(dir)) != NULL && !g_interrupted) {
        if (entry->d_name[0] == '.' &&
            (entry->d_name[1] == '\0' ||
             (entry->d_name[1] == '.' && entry->d_name[2] == '\0'))) {
            continue;
        }

        char *fullpath = bore_join_path(path, entry->d_name);

        if (bore_is_directory(fullpath)) {
            if (opts->recursive && !should_skip_dir(entry->d_name)) {
                total += bore_search_dir(fullpath, query, opts);
            }
        } else if (is_searchable_file(fullpath)) {
            total += bore_search_file(fullpath, query, opts);
        }

        free(fullpath);
    }

    closedir(dir);
    return total;
}

/*
 * Main search entry point.
 */
int bore_search(const char *pattern, const char **paths, int path_count, const bore_opts_t *opts)
{
    bore_query_t *query = bore_parse_query(pattern, opts);
    if (!query || query->term_count == 0) {
        bore_error("invalid search pattern");
        bore_free_query(query);
        return BORE_EXIT_ERROR;
    }

    int total_matches = 0;

    for (int i = 0; i < path_count && !g_interrupted; i++) {
        const char *path = paths[i];

        if (bore_is_directory(path)) {
            total_matches += bore_search_dir(path, query, opts);
        } else if (bore_file_exists(path)) {
            total_matches += bore_search_file(path, query, opts);
        } else {
            if (!opts->quiet) {
                bore_warn("'%s' does not exist", path);
            }
        }
    }

    bore_free_query(query);

    return total_matches > 0 ? BORE_EXIT_MATCH : BORE_EXIT_NO_MATCH;
}
