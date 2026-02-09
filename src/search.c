/*
 * search.c - Core search engine for bore
 *
 * Features:
 * - Lazy expansion: only expand terms that don't find exact matches
 * - Stopword filtering: common terms don't get expanded
 * - IDF weighting: common terms get lower scores
 * - Score threshold: filter out low-quality matches
 */

#include "bore.h"
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <dirent.h>

/* Global state */
static bore_opts_t *g_opts = NULL;
static bore_index_t *g_index = NULL;
static int g_total_matches = 0;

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

int bore_search_init(bore_opts_t *opts)
{
    g_opts = opts;
    g_total_matches = 0;
    g_index = NULL;

    /* Initialize semantic lookup tables */
    if (!opts->exact_match) {
        bore_addendum_init();
        bore_wordnet_init();
    }

    return 0;
}

void bore_search_cleanup(void)
{
    if (g_opts && !g_opts->exact_match) {
        bore_addendum_cleanup();
        bore_wordnet_cleanup();
    }

    if (g_index) {
        /* Save index for future runs */
        bore_index_save(g_index);
        bore_index_free(g_index);
        g_index = NULL;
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

/*
 * Extract unique terms from a line for TF-IDF indexing.
 * Returns count of unique terms, fills terms array.
 */
static int extract_unique_terms(const char *line, const char **terms, int max_terms)
{
    static char term_storage[BORE_MAX_TOKENS][BORE_MAX_WORD];
    int count = 0;

    char *linecopy = bore_strdup(line);
    const char *p = linecopy;

    while (*p && count < max_terms) {
        while (*p && !isalnum((unsigned char)*p)) p++;
        if (!*p) break;

        const char *start = p;
        while (*p && (isalnum((unsigned char)*p) || *p == '_')) p++;

        size_t len = (size_t)(p - start);
        if (len > 0 && len < BORE_MAX_WORD) {
            /* Split identifier */
            char *ident = bore_strndup(start, len);
            char *parts[BORE_MAX_TERMS];
            int part_count = bore_split_identifier(ident, parts, BORE_MAX_TERMS);

            for (int i = 0; i < part_count && count < max_terms; i++) {
                /* Check for duplicate */
                bool dup = false;
                for (int j = 0; j < count; j++) {
                    if (strcasecmp(terms[j], parts[i]) == 0) {
                        dup = true;
                        break;
                    }
                }
                if (!dup) {
                    strncpy(term_storage[count], parts[i], BORE_MAX_WORD - 1);
                    term_storage[count][BORE_MAX_WORD - 1] = '\0';
                    bore_str_tolower(term_storage[count]);
                    terms[count] = term_storage[count];
                    count++;
                }
                free(parts[i]);
            }
            free(ident);
        }
    }

    free(linecopy);
    return count;
}

/*
 * Check if a line matches any of the expanded terms.
 * Returns match score (0 = no match, higher = better).
 *
 * Scoring:
 * - BORE_SCORE_EXACT (100): exact original term match
 * - BORE_SCORE_ABBREV (50): abbreviation match (first few synonyms from addendum)
 * - BORE_SCORE_SYNONYM (20): close synonym
 * - BORE_SCORE_DISTANT (5): distant synonym
 *
 * Score is multiplied by IDF weight (0.1 to 1.0) for each matched term.
 */
static int line_matches(const char *line, bore_query_t *query,
                        const bore_opts_t *opts, bool *found_exact)
{
    char *linecopy = bore_strdup(line);
    char *words[BORE_MAX_TOKENS];
    int word_count = 0;

    /* Tokenize line */
    const char *p = linecopy;
    while (*p && word_count < BORE_MAX_TOKENS) {
        while (*p && !isalnum((unsigned char)*p)) p++;
        if (!*p) break;

        const char *start = p;
        while (*p && (isalnum((unsigned char)*p) || *p == '_')) p++;

        size_t len = (size_t)(p - start);
        if (len > 0 && len < BORE_MAX_WORD) {
            words[word_count++] = bore_strndup(start, len);
        }
    }

    double score = 0.0;
    int terms_matched = 0;
    *found_exact = true;  /* Assume exact until proven otherwise */

    for (int i = 0; i < query->term_count; i++) {
        const bore_expansion_t *exp = &query->expansions[i];
        bool term_matched = false;
        bool exact_for_this_term = false;
        double term_score = 0.0;

        for (int w = 0; w < word_count && !term_matched; w++) {
            char *parts[BORE_MAX_TERMS];
            int part_count = bore_split_identifier(words[w], parts, BORE_MAX_TERMS);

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

                        /* Determine score based on which term matched */
                        double base_score;
                        if (t == 0) {
                            /* Original term - exact match */
                            base_score = BORE_SCORE_EXACT;
                            exact_for_this_term = true;
                        } else if (t < 3) {
                            /* First few synonyms (likely abbreviations) */
                            base_score = BORE_SCORE_ABBREV;
                        } else if (t < 6) {
                            /* Close synonyms */
                            base_score = BORE_SCORE_SYNONYM;
                        } else {
                            /* Distant synonyms */
                            base_score = BORE_SCORE_DISTANT;
                        }

                        /* Apply IDF weight */
                        double idf = bore_idf_weight(g_index, exp->terms[t]);
                        term_score = base_score * idf;
                        break;
                    }
                }
            }

            bore_free_words(parts, part_count);
        }

        if (term_matched) {
            terms_matched++;
            score += term_score;
        }

        if (!exact_for_this_term) {
            *found_exact = false;
        }
    }

    /* Free allocated words */
    for (int i = 0; i < word_count; i++) {
        free(words[i]);
    }
    free(linecopy);

    /* All query terms must match */
    if (terms_matched < query->term_count) {
        return 0;
    }

    return (int)score;
}

/*
 * Search a single file.
 * Returns number of matches found.
 */
int bore_search_file(const char *path, bore_query_t *query, const bore_opts_t *opts)
{

    FILE *f = fopen(path, "r");
    if (!f) {
        if (!opts->quiet) {
            bore_warn("cannot open '%s'", path);
        }
        return 0;
    }

    /* Track files seen for coverage calculation */
    if (g_index) {
        bore_index_file_seen(g_index);
    }

    /* First pass: check for exact matches and collect terms for TF-IDF */
    char **lines = NULL;
    int *scores = NULL;
    bool *exact_matches = NULL;
    int line_count = 0;
    int line_cap = 0;

    const char *file_terms[BORE_MAX_TOKENS];
    int file_term_count = 0;

    bool any_exact_match = false;
    char linebuf[BORE_MAX_LINE];

    while (fgets(linebuf, sizeof(linebuf), f)) {
        /* Remove trailing newline */
        size_t len = strlen(linebuf);
        if (len > 0 && linebuf[len-1] == '\n') {
            linebuf[len-1] = '\0';
            len--;
        }
        if (len > 0 && linebuf[len-1] == '\r') {
            linebuf[len-1] = '\0';
        }

        if (line_count >= line_cap) {
            line_cap = line_cap ? line_cap * 2 : 256;
            lines = bore_realloc(lines, (size_t)line_cap * sizeof(char *));
            scores = bore_realloc(scores, (size_t)line_cap * sizeof(int));
            exact_matches = bore_realloc(exact_matches, (size_t)line_cap * sizeof(bool));
        }

        lines[line_count] = bore_strdup(linebuf);

        /* Extract terms for TF-IDF (only from first ~100 lines to limit memory) */
        if (line_count < 100 && g_index) {
            const char *line_terms[BORE_MAX_TOKENS];
            int lt_count = extract_unique_terms(linebuf, line_terms,
                                                BORE_MAX_TOKENS - file_term_count);
            for (int i = 0; i < lt_count && file_term_count < BORE_MAX_TOKENS; i++) {
                file_terms[file_term_count++] = line_terms[i];
            }
        }

        bool found_exact = false;
        scores[line_count] = line_matches(linebuf, query, opts, &found_exact);
        exact_matches[line_count] = found_exact;

        if (scores[line_count] > 0 && found_exact) {
            any_exact_match = true;
        }

        line_count++;
    }
    fclose(f);

    /* Update TF-IDF index with terms from this file */
    if (g_index && file_term_count > 0) {
        bore_index_update_df(g_index, file_terms, file_term_count);
    }

    /* Lazy expansion: if no exact matches found, expand query and re-score */
    if (!any_exact_match && !opts->exact_match) {
        /* Expand each term */
        for (int i = 0; i < query->term_count; i++) {
            bore_expansion_t *exp = &query->expansions[i];
            if (exp->count > 0) {
                expand_term(exp, exp->terms[0], opts);
            }
        }

        /* Re-score all lines with expanded query */
        for (int i = 0; i < line_count; i++) {
            bool found_exact;
            scores[i] = line_matches(lines[i], query, opts, &found_exact);
        }
    }

    /* Handle invert match */
    if (opts->invert_match) {
        for (int i = 0; i < line_count; i++) {
            scores[i] = scores[i] ? 0 : 1;
        }
    }

    /* Apply score threshold and count matches */
    int match_count = 0;
    for (int i = 0; i < line_count; i++) {
        if (scores[i] >= BORE_SCORE_THRESHOLD) {
            match_count++;
        } else {
            scores[i] = 0;  /* Below threshold - don't display */
        }
    }

    if (match_count == 0) {
        for (int i = 0; i < line_count; i++) {
            free(lines[i]);
        }
        free(lines);
        free(scores);
        free(exact_matches);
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
        /* Print matching lines with context */
        bool need_separator = false;
        int last_printed = -100;

        for (int i = 0; i < line_count; i++) {
            if (scores[i] > 0) {
                int start = i - opts->before_context;
                int end = i + opts->after_context;
                if (start < 0) start = 0;
                if (end >= line_count) end = line_count - 1;

                if (need_separator && start > last_printed + 1) {
                    bore_print_separator();
                }
                need_separator = (opts->before_context > 0 || opts->after_context > 0);

                for (int j = start; j <= end; j++) {
                    if (j > last_printed) {
                        bool is_match = (scores[j] > 0);
                        bore_print_match(path, j + 1, lines[j], opts, !is_match);
                        last_printed = j;
                    }
                }
            }
        }
    }

    /* Cleanup */
    for (int i = 0; i < line_count; i++) {
        free(lines[i]);
    }
    free(lines);
    free(scores);
    free(exact_matches);

    return match_count;
}

/*
 * Search directory recursively.
 */
int bore_search_dir(const char *path, bore_query_t *query, const bore_opts_t *opts)
{
    DIR *dir = opendir(path);
    if (!dir) {
        if (!opts->quiet) {
            bore_warn("cannot open directory '%s'", path);
        }
        return 0;
    }

    int total = 0;
    const struct dirent *entry;

    while ((entry = readdir(dir)) != NULL) {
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

    /* Initialize index for TF-IDF (use first path as root) */
    if (path_count > 0 && bore_is_directory(paths[0])) {
        g_index = bore_index_load(paths[0]);
    }

    int total_matches = 0;

    for (int i = 0; i < path_count; i++) {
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
