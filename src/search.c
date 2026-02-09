/*
 * search.c - Core search engine for bore
 *
 * Features:
 * - Lazy expansion: only expand terms that don't find exact matches
 * - Stopword filtering: common terms don't get expanded
 * - IDF weighting: common terms get lower scores
 * - Score threshold: filter out low-quality matches
 * - Incremental index saving with SIGINT handling
 */

#include "bore.h"
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <dirent.h>
#include <signal.h>
#include <time.h>
#include <unistd.h>

/* How often to save the index (every N files) */
#define INDEX_SAVE_INTERVAL 100

/* Probability of checking file freshness (1 in N) */
#define FRESHNESS_CHECK_ODDS 20  /* 5% chance */

/* Global state */
static bore_opts_t *g_opts = NULL;
static bore_index_t *g_index = NULL;
static int g_total_matches = 0;
static int g_files_since_save = 0;
static volatile sig_atomic_t g_interrupted = 0;
static unsigned int g_random_state = 0;

/* Signal handler for graceful Ctrl-C */
static void sigint_handler(int sig)
{
    (void)sig;
    g_interrupted = 1;
}

/* Save index if we have one */
static void save_index_if_needed(void)
{
    if (g_index && g_files_since_save > 0) {
        bore_index_save(g_index);
        g_files_since_save = 0;
    }
}

/* Simple xorshift random number generator */
static unsigned int fast_random(void)
{
    g_random_state ^= g_random_state << 13;
    g_random_state ^= g_random_state >> 17;
    g_random_state ^= g_random_state << 5;
    return g_random_state;
}

/* Should we check this file for freshness? (probabilistic) */
static bool should_check_freshness(void)
{
    return (fast_random() % FRESHNESS_CHECK_ODDS) == 0;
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
    g_index = NULL;
    g_files_since_save = 0;
    g_interrupted = 0;

    /* Seed random state from time */
    g_random_state = (unsigned int)time(NULL) ^ (unsigned int)getpid();
    if (g_random_state == 0) g_random_state = 1;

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
 * Search using cached tokens (fast path).
 * Returns array of line scores, or NULL if cache miss.
 * Caller must free returned array.
 */
static int *search_using_tokens(bore_file_entry_t *entry, bore_query_t *query,
                                 const bore_opts_t *opts, int *max_line_out,
                                 bool *any_exact_out)
{
    if (!entry || !entry->tokens || entry->token_count == 0) {
        return NULL;
    }

    /* Find max line number in tokens */
    int max_line = 0;
    for (int i = 0; i < entry->token_count; i++) {
        if (entry->tokens[i].line > max_line) {
            max_line = entry->tokens[i].line;
        }
    }

    if (max_line == 0) return NULL;

    /* Allocate per-line score tracking */
    int *line_scores = bore_calloc((size_t)(max_line + 1), sizeof(int));
    bool *line_exact = bore_calloc((size_t)(max_line + 1), sizeof(bool));
    int *terms_matched = bore_calloc((size_t)(max_line + 1), sizeof(int));

    /* For multi-term queries, track which terms matched on each line */
    bool **term_found_on_line = NULL;
    if (query->term_count > 1) {
        term_found_on_line = bore_calloc((size_t)(max_line + 1), sizeof(bool *));
        for (int i = 0; i <= max_line; i++) {
            term_found_on_line[i] = bore_calloc((size_t)query->term_count, sizeof(bool));
        }
    }

    *any_exact_out = false;

    /* Scan tokens */
    for (int i = 0; i < entry->token_count; i++) {
        const bore_token_t *tok = &entry->tokens[i];
        int line = tok->line;
        if (line <= 0 || line > max_line) continue;

        /* Check each query term */
        for (int q = 0; q < query->term_count; q++) {
            const bore_expansion_t *exp = &query->expansions[q];

            for (int t = 0; t < exp->count; t++) {
                bool match;
                if (opts->ignore_case) {
                    match = bore_str_eq_nocase(tok->word, exp->terms[t]);
                } else {
                    match = (strcmp(tok->word, exp->terms[t]) == 0);
                }

                if (match) {
                    /* Track that this term was found on this line */
                    if (term_found_on_line && !term_found_on_line[line][q]) {
                        term_found_on_line[line][q] = true;
                        terms_matched[line]++;
                    } else if (!term_found_on_line) {
                        terms_matched[line] = 1;
                    }

                    /* Calculate score */
                    double base_score;
                    if (t == 0) {
                        base_score = BORE_SCORE_EXACT;
                        line_exact[line] = true;
                        *any_exact_out = true;
                    } else if (t < 3) {
                        base_score = BORE_SCORE_ABBREV;
                    } else if (t < 6) {
                        base_score = BORE_SCORE_SYNONYM;
                    } else {
                        base_score = BORE_SCORE_DISTANT;
                    }

                    double idf = bore_idf_weight(g_index, exp->terms[t]);
                    int score = (int)(base_score * idf);

                    if (score > line_scores[line]) {
                        line_scores[line] = score;
                    }
                    break;  /* Found match for this term, move to next */
                }
            }
        }
    }

    /* For multi-term queries, zero out lines that don't have all terms */
    if (query->term_count > 1) {
        for (int i = 0; i <= max_line; i++) {
            if (terms_matched[i] < query->term_count) {
                line_scores[i] = 0;
            }
        }
        /* Free term tracking */
        for (int i = 0; i <= max_line; i++) {
            free(term_found_on_line[i]);
        }
        free(term_found_on_line);
    }

    free(line_exact);
    free(terms_matched);

    *max_line_out = max_line;
    return line_scores;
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
 * Search a single file.
 * Returns number of matches found.
 */
int bore_search_file(const char *path, bore_query_t *query, const bore_opts_t *opts)
{
    /* Check for interrupt */
    if (g_interrupted) {
        return 0;
    }

    /* Track files seen for coverage calculation */
    if (g_index) {
        bore_index_file_seen(g_index);
    }

    /* Try to use cached tokens (fast path) */
    bore_file_entry_t *entry = NULL;
    bool cache_valid = false;

    if (g_index) {
        /* Update index (checks mtime, only re-tokenizes if needed) */
        int update_result = bore_index_update_file(g_index, path);
        if (update_result < 0) {
            /* File doesn't exist or can't be read */
            return 0;
        }

        entry = bore_index_get_file(g_index, path);
        cache_valid = (entry && entry->tokens && entry->token_count > 0);

        /* Periodic save */
        g_files_since_save++;
        if (g_files_since_save >= INDEX_SAVE_INTERVAL) {
            save_index_if_needed();
        }
    }

    int *line_scores = NULL;
    int max_line = 0;
    bool any_exact_match = false;

    if (cache_valid) {
        /* Fast path: search using cached tokens */
        line_scores = search_using_tokens(entry, query, opts, &max_line, &any_exact_match);

        /* Lazy expansion if no exact matches */
        if (line_scores && !any_exact_match && !opts->exact_match) {
            for (int i = 0; i < query->term_count; i++) {
                bore_expansion_t *exp = &query->expansions[i];
                if (exp->count > 0) {
                    expand_term(exp, exp->terms[0], opts);
                }
            }
            /* Re-search with expanded terms */
            free(line_scores);
            line_scores = search_using_tokens(entry, query, opts, &max_line, &any_exact_match);
        }
    }

    /* If no cache or cache search failed, fall back to reading file */
    if (!line_scores) {
        FILE *f = fopen(path, "r");
        if (!f) {
            if (!opts->quiet) {
                bore_warn("cannot open '%s'", path);
            }
            return 0;
        }

        /* Read file and search line by line */
        int line_cap = 256;
        line_scores = bore_calloc((size_t)line_cap, sizeof(int));
        max_line = 0;

        char linebuf[BORE_MAX_LINE];
        while (fgets(linebuf, sizeof(linebuf), f)) {
            max_line++;
            if (max_line >= line_cap) {
                line_cap *= 2;
                line_scores = bore_realloc(line_scores, (size_t)line_cap * sizeof(int));
                memset(line_scores + max_line, 0, (size_t)(line_cap - max_line) * sizeof(int));
            }

            size_t len = strlen(linebuf);
            if (len > 0 && linebuf[len-1] == '\n') linebuf[len-1] = '\0';

            bool found_exact;
            line_scores[max_line] = line_matches(linebuf, query, opts, &found_exact);
            if (line_scores[max_line] > 0 && found_exact) {
                any_exact_match = true;
            }
        }
        fclose(f);

        /* Lazy expansion */
        if (!any_exact_match && !opts->exact_match) {
            for (int i = 0; i < query->term_count; i++) {
                bore_expansion_t *exp = &query->expansions[i];
                if (exp->count > 0) {
                    expand_term(exp, exp->terms[0], opts);
                }
            }
            /* Re-read and re-score - this is the slow fallback path */
            f = fopen(path, "r");
            if (f) {
                int line_num = 0;
                while (fgets(linebuf, sizeof(linebuf), f)) {
                    line_num++;
                    if (line_num <= max_line) {
                        bool found_exact;
                        line_scores[line_num] = line_matches(linebuf, query, opts, &found_exact);
                    }
                }
                fclose(f);
            }
        }
    }

    /* Handle invert match */
    if (opts->invert_match) {
        for (int i = 1; i <= max_line; i++) {
            line_scores[i] = line_scores[i] ? 0 : 1;
        }
    }

    /* Apply score threshold and count matches */
    int match_count = 0;
    for (int i = 1; i <= max_line; i++) {
        if (line_scores[i] >= BORE_SCORE_THRESHOLD) {
            match_count++;
        } else {
            line_scores[i] = 0;
        }
    }

    if (match_count == 0) {
        free(line_scores);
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

                for (int j = start; j <= end; j++) {
                    if (j > last_printed && lines[j]) {
                        bool is_match = (line_scores[j] > 0);
                        bore_print_match(path, j, lines[j], opts, !is_match);
                        last_printed = j;
                    }
                }
            }
        }

        /* Cleanup lines */
        for (int i = 1; i <= max_line; i++) {
            free(lines[i]);
        }
        free(lines);
    }

    free(line_scores);
    return match_count;
}

/*
 * Search directory recursively.
 * In Phase 2, only processes files NOT already in the index.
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
            /* Skip files already in index (searched in Phase 1) */
            if (!g_index || !bore_index_get_file(g_index, fullpath)) {
                total += bore_search_file(fullpath, query, opts);
            }
        }

        free(fullpath);
    }

    closedir(dir);
    return total;
}

/*
 * Search an indexed file entry using cached tokens.
 * Returns number of matches found.
 */
static int search_indexed_entry(bore_file_entry_t *entry, bore_query_t *query,
                                 const bore_opts_t *opts)
{
    if (!entry || !entry->tokens || entry->token_count == 0) {
        return 0;
    }

    /* Probabilistic freshness check */
    if (should_check_freshness()) {
        uint64_t mtime = bore_file_mtime(entry->path);
        uint64_t size = bore_file_size(entry->path);
        if (mtime != entry->mtime || size != entry->size) {
            /* File changed - re-index it */
            free(entry->tokens);
            entry->tokens = NULL;
            entry->token_count = 0;
            /* Will be re-indexed on next full scan */
            return 0;
        }
    }

    int max_line = 0;
    bool any_exact_match = false;
    int *line_scores = search_using_tokens(entry, query, opts, &max_line, &any_exact_match);

    if (!line_scores) {
        return 0;
    }

    /* Lazy expansion if no exact matches */
    if (!any_exact_match && !opts->exact_match) {
        for (int i = 0; i < query->term_count; i++) {
            bore_expansion_t *exp = &query->expansions[i];
            if (exp->count > 0) {
                expand_term(exp, exp->terms[0], opts);
            }
        }
        free(line_scores);
        line_scores = search_using_tokens(entry, query, opts, &max_line, &any_exact_match);
        if (!line_scores) {
            return 0;
        }
    }

    /* Handle invert match */
    if (opts->invert_match) {
        for (int i = 1; i <= max_line; i++) {
            line_scores[i] = line_scores[i] ? 0 : 1;
        }
    }

    /* Apply score threshold and count matches */
    int match_count = 0;
    for (int i = 1; i <= max_line; i++) {
        if (line_scores[i] >= BORE_SCORE_THRESHOLD) {
            match_count++;
        } else {
            line_scores[i] = 0;
        }
    }

    if (match_count == 0) {
        free(line_scores);
        return 0;
    }

    g_total_matches += match_count;

    /* Output based on options */
    if (opts->quiet) {
        /* No output */
    } else if (opts->files_only) {
        bore_print_filename(entry->path);
    } else if (opts->count_only) {
        bore_print_count(entry->path, match_count, opts);
    } else {
        /* Need to read file content for output */
        char **lines = read_lines_for_output(entry->path, max_line);
        if (lines) {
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

                    for (int j = start; j <= end; j++) {
                        if (j > last_printed && lines[j]) {
                            bool is_match = (line_scores[j] > 0);
                            bore_print_match(entry->path, j, lines[j], opts, !is_match);
                            last_printed = j;
                        }
                    }
                }
            }

            for (int i = 1; i <= max_line; i++) {
                free(lines[i]);
            }
            free(lines);
        }
    }

    free(line_scores);
    return match_count;
}

/*
 * Check if path is under any of the search paths.
 */
static bool path_is_under(const char *path, const char **search_paths, int path_count)
{
    for (int i = 0; i < path_count; i++) {
        size_t len = strlen(search_paths[i]);
        if (strncmp(path, search_paths[i], len) == 0) {
            /* Check it's a proper prefix (followed by / or end) */
            if (path[len] == '\0' || path[len] == '/') {
                return true;
            }
        }
    }
    return false;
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

    /* Initialize index for TF-IDF at repo root (or first search path) */
    if (path_count > 0) {
        char *repo_root = bore_find_repo_root(paths[0]);
        if (repo_root) {
            g_index = bore_index_load(repo_root);
            free(repo_root);
        } else if (bore_is_directory(paths[0])) {
            g_index = bore_index_load(paths[0]);
        }
    }

    int total_matches = 0;

    /*
     * Phase 1: Search through cached index entries (fast - no filesystem traversal)
     * This finds matches in files we've seen before.
     */
    if (g_index && g_index->file_count > 0) {
        for (uint32_t i = 0; i < g_index->file_count && !g_interrupted; i++) {
            bore_file_entry_t *entry = &g_index->files[i];

            /* Only search files under requested paths */
            if (path_is_under(entry->path, paths, path_count)) {
                total_matches += search_indexed_entry(entry, query, opts);
            }
        }
    }

    /*
     * Phase 2: Walk directories looking for new files (files not in index).
     * This is slower but catches newly added files.
     */
    for (int i = 0; i < path_count && !g_interrupted; i++) {
        const char *path = paths[i];

        if (bore_is_directory(path)) {
            total_matches += bore_search_dir(path, query, opts);
        } else if (bore_file_exists(path)) {
            /* Single file - check if already searched in Phase 1 */
            if (!g_index || !bore_index_get_file(g_index, path)) {
                total_matches += bore_search_file(path, query, opts);
            }
        } else {
            if (!opts->quiet) {
                bore_warn("'%s' does not exist", path);
            }
        }
    }

    /* Save index on interrupt (cleanup will also save, but be explicit) */
    if (g_interrupted) {
        save_index_if_needed();
    }

    bore_free_query(query);

    return total_matches > 0 ? BORE_EXIT_MATCH : BORE_EXIT_NO_MATCH;
}
