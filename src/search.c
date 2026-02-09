/*
 * search.c - Core search engine for bore
 */

#include "bore.h"
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <dirent.h>

/* Global options pointer */
static bore_opts_t *g_opts = NULL;

/* Total match count for exit code */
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

/* Should we skip this directory? */
static bool should_skip_dir(const char *name)
{
    /* Skip hidden directories and common non-source dirs */
    if (name[0] == '.') return true;
    if (strcmp(name, "node_modules") == 0) return true;
    if (strcmp(name, "__pycache__") == 0) return true;
    if (strcmp(name, "vendor") == 0) return true;
    if (strcmp(name, "target") == 0) return true;  /* Rust, Maven */
    if (strcmp(name, "build") == 0) return true;
    if (strcmp(name, "dist") == 0) return true;
    if (strcmp(name, "venv") == 0) return true;
    if (strcmp(name, "env") == 0) return true;
    return false;
}

int bore_search_init(bore_opts_t *opts)
{
    g_opts = opts;
    g_total_matches = 0;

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
    g_opts = NULL;
}

/*
 * Parse query string into search query with expanded terms.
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

        /* For each word in the split term, add to expansion */
        for (int j = 0; j < split_count && exp->count < BORE_MAX_SYNONYMS; j++) {
            char *word = split_words[j];
            if (opts->ignore_case) {
                bore_str_tolower(word);
            }

            /* Add original term */
            exp->terms[exp->count++] = bore_strdup(word);

            /* Get synonyms if semantic search is enabled */
            if (!opts->exact_match && exp->count < BORE_MAX_SYNONYMS) {
                const char *synonyms[BORE_MAX_SYNONYMS];
                int nsyn;

                /* Try addendum first (programmer terms) */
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

                /* Then WordNet */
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

            free(word);
        }

        exp->is_original = true;
    }

    free(qcopy);
    return q;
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
 */
static int line_matches(const char *line, const bore_query_t *query, const bore_opts_t *opts)
{
    /* Split line into tokens (identifiers) */
    char *linecopy = bore_strdup(line);
    char *words[BORE_MAX_TOKENS];
    int word_count = 0;

    /* Simple tokenization - extract words */
    const char *p = linecopy;
    while (*p && word_count < BORE_MAX_TOKENS) {
        /* Skip non-alphanumeric */
        while (*p && !isalnum((unsigned char)*p)) p++;
        if (!*p) break;

        const char *start = p;
        while (*p && (isalnum((unsigned char)*p) || *p == '_')) p++;

        size_t len = (size_t)(p - start);
        if (len > 0 && len < BORE_MAX_WORD) {
            words[word_count++] = bore_strndup(start, len);
        }
    }

    /* Now split each word (handle camelCase etc.) and check against query */
    int score = 0;
    int terms_matched = 0;

    for (int i = 0; i < query->term_count; i++) {
        const bore_expansion_t *exp = &query->expansions[i];
        bool term_matched = false;

        for (int w = 0; w < word_count && !term_matched; w++) {
            /* Split the identifier */
            char *parts[BORE_MAX_TERMS];
            int part_count = bore_split_identifier(words[w], parts, BORE_MAX_TERMS);

            for (int pi = 0; pi < part_count && !term_matched; pi++) {
                /* Check against each expanded term */
                for (int t = 0; t < exp->count; t++) {
                    bool match;
                    if (opts->ignore_case) {
                        match = bore_str_eq_nocase(parts[pi], exp->terms[t]);
                    } else {
                        match = (strcmp(parts[pi], exp->terms[t]) == 0);
                    }

                    if (match) {
                        term_matched = true;
                        /* Score: original term = 10, first synonym = 5, others = 1 */
                        if (t == 0) {
                            score += 10;  /* Exact original match */
                        } else if (t < 5) {
                            score += 5;   /* Close synonym */
                        } else {
                            score += 1;   /* Distant synonym */
                        }
                        break;
                    }
                }
            }

            bore_free_words(parts, part_count);
        }

        if (term_matched) {
            terms_matched++;
        }
    }

    /* Free allocated words */
    for (int i = 0; i < word_count; i++) {
        free(words[i]);
    }
    free(linecopy);

    /* All query terms must match for a successful match */
    if (terms_matched < query->term_count) {
        return 0;
    }

    return score;
}

/*
 * Search a single file.
 * Returns number of matches found.
 */
int bore_search_file(const char *path, const bore_query_t *query, const bore_opts_t *opts)
{
    FILE *f = fopen(path, "r");
    if (!f) {
        if (!opts->quiet) {
            bore_warn("cannot open '%s'", path);
        }
        return 0;
    }

    /* Read all lines for context support */
    char **lines = NULL;
    int *scores = NULL;
    int line_count = 0;
    int line_cap = 0;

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
        }
        lines[line_count] = bore_strdup(linebuf);
        scores[line_count] = line_matches(linebuf, query, opts);
        line_count++;
    }
    fclose(f);

    /* Handle invert match */
    if (opts->invert_match) {
        for (int i = 0; i < line_count; i++) {
            scores[i] = scores[i] ? 0 : 1;
        }
    }

    /* Count matches */
    int match_count = 0;
    for (int i = 0; i < line_count; i++) {
        if (scores[i] > 0) match_count++;
    }

    if (match_count == 0) {
        /* No matches - cleanup and return */
        for (int i = 0; i < line_count; i++) {
            free(lines[i]);
        }
        free(lines);
        free(scores);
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
        int last_printed = -100;  /* Track last printed line for context merging */

        for (int i = 0; i < line_count; i++) {
            if (scores[i] > 0) {
                int start = i - opts->before_context;
                int end = i + opts->after_context;
                if (start < 0) start = 0;
                if (end >= line_count) end = line_count - 1;

                /* Print separator if gap from last printed region */
                if (need_separator && start > last_printed + 1) {
                    bore_print_separator();
                }
                need_separator = (opts->before_context > 0 || opts->after_context > 0);

                /* Print context and match */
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

    return match_count;
}

/*
 * Search directory recursively.
 */
int bore_search_dir(const char *path, const bore_query_t *query, const bore_opts_t *opts)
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
            continue;  /* Skip . and .. */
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
