/*
 * tfidf.c - Stopword handling for bore
 *
 * Stopwords are common terms that shouldn't trigger synonym expansion
 * because they would generate too many false positives.
 */

#include "bore.h"
#include <string.h>
#include <strings.h>

/*
 * Programming stopwords - terms too common to meaningfully expand.
 * These will still match exactly, but won't trigger synonym expansion.
 */
static const char *stopwords[] = {
    /* Single letters often used as variables */
    "a", "b", "c", "d", "e", "f", "g", "h", "i", "j", "k", "l", "m",
    "n", "o", "p", "q", "r", "s", "t", "u", "v", "w", "x", "y", "z",

    /* Extremely common programming terms */
    "get", "set", "new", "add", "del", "put",
    "if", "else", "for", "while", "do", "switch", "case",
    "int", "char", "void", "bool", "var", "let", "const",
    "true", "false", "null", "nil", "none",
    "this", "self", "super",
    "return", "break", "continue",
    "public", "private", "protected", "static",
    "class", "struct", "enum", "interface",
    "import", "from", "use", "include", "require",
    "function", "func", "fn", "def", "fun",
    "is", "in", "as", "to", "of", "on", "at", "by",
    "and", "or", "not", "the",
    "data", "type", "value", "key", "id", "name",
    "err", "error", "ok",
    "init", "main", "run", "start", "stop",
    "test", "spec",

    NULL
};

static bool bore_is_stopword(const char *term)
{
    if (!term) return true;

    for (const char **sw = stopwords; *sw; sw++) {
        if (strcasecmp(term, *sw) == 0) {
            return true;
        }
    }
    return false;
}

bool bore_should_skip_expansion(const char *term)
{
    if (!term) return true;

    /* Skip very short terms (1-2 chars) */
    size_t len = strlen(term);
    if (len <= 2) return true;

    /* Skip stopwords */
    if (bore_is_stopword(term)) return true;

    return false;
}
