/*
 * patterns.h - Language-specific definition/reference patterns for bore
 */

#ifndef BORE_PATTERNS_H
#define BORE_PATTERNS_H

#include <stdbool.h>

/* Language identifiers */
typedef enum {
    BORE_LANG_UNKNOWN = 0,
    BORE_LANG_C,
    BORE_LANG_CPP,
    BORE_LANG_GO,
    BORE_LANG_PYTHON,
    BORE_LANG_JAVASCRIPT,
    BORE_LANG_TYPESCRIPT,
    BORE_LANG_RUST,
    BORE_LANG_JAVA,
    BORE_LANG_RUBY,
    BORE_LANG_PHP,
    BORE_LANG_SWIFT,
    BORE_LANG_KOTLIN,
    BORE_LANG_SCALA,
    BORE_LANG_LUA,
    BORE_LANG_SHELL,
    BORE_LANG_OCAML,     /* .ml, .mli */
    BORE_LANG_CSHARP,    /* .cs */
    BORE_LANG_ELIXIR,    /* .ex, .exs */
    BORE_LANG_HASKELL,   /* .hs, .lhs */
    BORE_LANG_ZIG,       /* .zig */
    BORE_LANG_COUNT
} bore_lang_t;

/* Match type */
typedef enum {
    BORE_MATCH_NONE = 0,
    BORE_MATCH_DEFINITION,    /* This is a definition */
    BORE_MATCH_REFERENCE      /* This is a reference/usage */
} bore_match_type_t;

/* Detect language from file extension */
bore_lang_t bore_detect_language(const char *path);

/* Get language name string */
const char *bore_lang_name(bore_lang_t lang);

/*
 * Check if a line contains a definition of the given identifier.
 * Returns BORE_MATCH_DEFINITION if it's a definition,
 * BORE_MATCH_REFERENCE if it's a reference,
 * BORE_MATCH_NONE if no match.
 */
bore_match_type_t bore_check_definition(const char *line, const char *identifier,
                                         bore_lang_t lang, bool ignore_case);

/*
 * Extract the scope (enclosing function/class) from context.
 * Returns allocated string with scope name, or NULL if not found.
 * Caller must free the returned string.
 */
char *bore_extract_scope(char * const *lines, int line_count, int match_line,
                         bore_lang_t lang);

#endif /* BORE_PATTERNS_H */
