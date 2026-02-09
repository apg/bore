/*
 * tfidf.c - TF-IDF scoring and stopword handling for bore
 */

#include "bore.h"
#include <string.h>
#include <strings.h>
#include <math.h>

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

bool bore_is_stopword(const char *term)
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

/*
 * Calculate IDF weight for a term.
 *
 * Returns a value between 0.1 (very common) and 1.0 (rare).
 *
 * Formula: clamp(log(N/df) / log(N), 0.1, 1.0)
 *
 * Where:
 *   N = total documents in index
 *   df = documents containing this term
 *
 * If index has low coverage or term not found, returns 1.0 (no penalty).
 */
double bore_idf_weight(const bore_index_t *idx, const char *term)
{
    if (!idx || !term) return 1.0;

    /* If index has very low coverage, don't penalize anything */
    double coverage = bore_index_coverage(idx);
    if (coverage < BORE_COVERAGE_LOW) {
        return 1.0;
    }

    uint32_t df = bore_index_get_df(idx, term);
    uint32_t N = idx->total_docs;

    /* Term not in index - assume it's rare, no penalty */
    if (df == 0 || N == 0) {
        return 1.0;
    }

    /* Calculate IDF weight */
    double idf = log((double)N / (double)df);
    double max_idf = log((double)N);  /* Maximum possible IDF (term in 1 doc) */

    if (max_idf <= 0) {
        return 1.0;
    }

    double weight = idf / max_idf;

    /* Clamp to [0.1, 1.0] */
    if (weight < 0.1) weight = 0.1;
    if (weight > 1.0) weight = 1.0;

    /* Blend based on coverage - partial index means partial confidence */
    /* At 20% coverage, use 0% of IDF weight (return 1.0) */
    /* At 80% coverage, use 100% of IDF weight */
    /* Linear interpolation in between */
    if (coverage < BORE_COVERAGE_HIGH) {
        double blend = (coverage - BORE_COVERAGE_LOW) /
                       (BORE_COVERAGE_HIGH - BORE_COVERAGE_LOW);
        weight = 1.0 - blend * (1.0 - weight);
    }

    return weight;
}
