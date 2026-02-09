/*
 * bore.h - Main header for bore semantic code search tool
 */

#ifndef BORE_H
#define BORE_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>

/* Version */
#define BORE_VERSION "0.2.0"

/* Index magic and version */
#define BORE_INDEX_MAGIC 0x424F5245  /* "BORE" */
#define BORE_INDEX_VERSION 3

/* Limits */
#define BORE_MAX_PATH 4096
#define BORE_MAX_LINE 8192
#define BORE_MAX_WORD 256
#define BORE_MAX_TERMS 64
#define BORE_MAX_SYNONYMS 8       /* Reduced from 32 - top 8 synonyms only */
#define BORE_MAX_TOKENS 1024
#define BORE_MAX_DF_ENTRIES 16384 /* Max unique terms in document frequency table */

/* Scoring thresholds */
#define BORE_SCORE_EXACT     100  /* Exact original term match */
#define BORE_SCORE_ABBREV    50   /* Abbreviation match (func->function) */
#define BORE_SCORE_SYNONYM   20   /* Close synonym match */
#define BORE_SCORE_DISTANT   5    /* Distant synonym */
#define BORE_SCORE_THRESHOLD 10   /* Minimum score to display */

/* TF-IDF blending thresholds */
#define BORE_COVERAGE_LOW    0.2  /* Below this, use heuristics only */
#define BORE_COVERAGE_HIGH   0.8  /* Above this, use TF-IDF only */

/* ============================================================================
 * Configuration / Options
 * ============================================================================ */

typedef struct {
    /* Output options (grep-compatible) */
    bool count_only;        /* -c: show count per file */
    bool files_only;        /* -l: show only filenames */
    bool line_numbers;      /* -n: show line numbers (default on) */
    bool quiet;             /* -q: quiet mode, just exit code */
    bool no_filename;       /* -h: suppress filename prefix */
    bool with_filename;     /* -H: always show filename */

    /* Context lines */
    int before_context;     /* -B n: lines before match */
    int after_context;      /* -A n: lines after match */

    /* Search options */
    bool exact_match;       /* -e: disable semantic expansion */
    bool recursive;         /* -r: recursive search */
    bool force_index;       /* --index: force reindex */
    bool ignore_case;       /* -i: case insensitive */
    bool invert_match;      /* -v: invert match */

    /* Internal state */
    bool multiple_files;    /* showing multiple files */
} bore_opts_t;

/* ============================================================================
 * Data Structures
 * ============================================================================ */

/* Token from source code */
typedef struct {
    char word[BORE_MAX_WORD];
    int line;
    int col;
} bore_token_t;

/* Expanded search term */
typedef struct {
    char *terms[BORE_MAX_SYNONYMS];
    int count;
    bool is_original;  /* true for original query term */
} bore_expansion_t;

/* Search query */
typedef struct {
    char *original;
    bore_expansion_t *expansions;
    int term_count;
} bore_query_t;

/* Match result */
typedef struct {
    char *filename;
    int line_num;
    int col;
    char *line_content;
    int score;  /* higher = better match (exact > synonym > partial) */
} bore_match_t;

/* File index entry */
typedef struct {
    char path[BORE_MAX_PATH];
    uint64_t mtime;
    uint64_t size;
    uint32_t hash;
    bore_token_t *tokens;
    int token_count;
} bore_file_entry_t;

/* Document frequency entry for TF-IDF */
typedef struct {
    char term[BORE_MAX_WORD];
    uint32_t doc_count;  /* Number of documents containing this term */
} bore_df_entry_t;

/* Hash table bucket for file lookups */
typedef struct {
    uint32_t hash;           /* Path hash (0 = empty slot) */
    uint32_t file_idx;       /* Index into files array */
} bore_file_hash_t;

#define BORE_HASH_TABLE_SIZE 65536  /* Must be power of 2 */

/* Index cache with TF-IDF support */
typedef struct {
    uint32_t magic;
    uint32_t version;
    uint32_t file_count;
    uint32_t file_cap;       /* Capacity of files array */
    bore_file_entry_t *files;
    char *root_path;

    /* Hash table for O(1) file lookups by path */
    bore_file_hash_t *file_hash;

    /* TF-IDF document frequency table */
    bore_df_entry_t *df_table;
    uint32_t df_count;       /* Number of entries in df_table */
    uint32_t total_docs;     /* Total documents indexed */
    uint32_t files_seen;     /* Total files encountered (indexed or not) */
} bore_index_t;

/* ============================================================================
 * util.c - Utilities
 * ============================================================================ */

/* Hash functions */
uint32_t bore_hash_string(const char *str);
uint32_t bore_hash_file(const char *path);

/* String utilities */
char *bore_strdup(const char *s);
char *bore_strndup(const char *s, size_t n);
void bore_str_tolower(char *s);
bool bore_str_eq_nocase(const char *a, const char *b);

/* File utilities */
char *bore_read_file(const char *path, size_t *len);
char *bore_read_line(FILE *f, char *buf, size_t bufsize);
bool bore_file_exists(const char *path);
uint64_t bore_file_mtime(const char *path);
uint64_t bore_file_size(const char *path);
bool bore_is_directory(const char *path);
bool bore_is_text_file(const char *path);
char *bore_join_path(const char *dir, const char *file);
char *bore_find_repo_root(const char *start_path);

/* Memory */
void *bore_malloc(size_t size);
void *bore_calloc(size_t nmemb, size_t size);
void *bore_realloc(void *ptr, size_t size);

/* ============================================================================
 * split.c - Identifier Splitting
 * ============================================================================ */

/* Split identifier into component words */
int bore_split_identifier(const char *ident, char **words, int max_words);

/* Free split words */
void bore_free_words(char **words, int count);

/* ============================================================================
 * addendum.c - Programmer's Terminology
 * ============================================================================ */

/* Initialize addendum (load default + user addendum) */
int bore_addendum_init(void);

/* Cleanup addendum */
void bore_addendum_cleanup(void);

/* Get synonyms for a term from addendum */
int bore_addendum_lookup(const char *term, const char **synonyms, int max);

/* ============================================================================
 * wordnet.c - Embedded WordNet
 * ============================================================================ */

/* Initialize WordNet data */
int bore_wordnet_init(void);

/* Cleanup WordNet */
void bore_wordnet_cleanup(void);

/* Get synonyms from WordNet */
int bore_wordnet_lookup(const char *term, const char **synonyms, int max);

/* ============================================================================
 * search.c - Search Engine
 * ============================================================================ */

/* Initialize search engine */
int bore_search_init(bore_opts_t *opts);

/* Cleanup search engine */
void bore_search_cleanup(void);

/* Parse query string into search query */
bore_query_t *bore_parse_query(const char *query, const bore_opts_t *opts);

/* Free query */
void bore_free_query(bore_query_t *q);

/* Search a single file */
int bore_search_file(const char *path, bore_query_t *query, const bore_opts_t *opts);

/* Search directory recursively */
int bore_search_dir(const char *path, bore_query_t *query, const bore_opts_t *opts);

/* Main search entry point */
int bore_search(const char *pattern, const char **paths, int path_count, const bore_opts_t *opts);

/* ============================================================================
 * index.c - Index Cache
 * ============================================================================ */

/* Load or create index for directory */
bore_index_t *bore_index_load(const char *root);

/* Save index */
int bore_index_save(bore_index_t *idx);

/* Free index */
void bore_index_free(bore_index_t *idx);

/* Get/update file entry in index */
bore_file_entry_t *bore_index_get_file(bore_index_t *idx, const char *path);

/* Tokenize file and update index */
int bore_index_update_file(bore_index_t *idx, const char *path);

/* Update document frequency table with terms from a file */
void bore_index_update_df(bore_index_t *idx, const char **terms, int term_count);

/* Get document frequency for a term */
uint32_t bore_index_get_df(const bore_index_t *idx, const char *term);

/* Get index coverage ratio (0.0 to 1.0) */
double bore_index_coverage(const bore_index_t *idx);

/* Increment files_seen counter */
void bore_index_file_seen(bore_index_t *idx);

/* ============================================================================
 * tfidf.c - TF-IDF Scoring
 * ============================================================================ */

/* Calculate IDF weight for a term (0.1 to 1.0) */
double bore_idf_weight(const bore_index_t *idx, const char *term);

/* Check if term is a stopword (too common to expand) */
bool bore_is_stopword(const char *term);

/* Check if term should skip expansion (stopword or too short) */
bool bore_should_skip_expansion(const char *term);

/* ============================================================================
 * output.c - Output Formatting
 * ============================================================================ */

/* Initialize output (setup colors if tty) */
void bore_output_init(bore_opts_t *opts);

/* Print a match */
void bore_print_match(const char *filename, int line_num, const char *line,
                      const bore_opts_t *opts, bool is_context);

/* Print file count */
void bore_print_count(const char *filename, int count, const bore_opts_t *opts);

/* Print filename only */
void bore_print_filename(const char *filename);

/* Print context separator */
void bore_print_separator(void);

/* ============================================================================
 * Error handling
 * ============================================================================ */

/* Exit codes */
#define BORE_EXIT_MATCH    0
#define BORE_EXIT_NO_MATCH 1
#define BORE_EXIT_ERROR    2

/* Error printing */
void bore_error(const char *fmt, ...);
void bore_warn(const char *fmt, ...);

#endif /* BORE_H */
