/*
 * split.c - Identifier splitting for bore
 *
 * Handles: camelCase, PascalCase, snake_case, SCREAMING_SNAKE, kebab-case
 */

#include "bore.h"
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

/*
 * Split an identifier into component words.
 *
 * Examples:
 *   "getUserName" -> ["get", "user", "name"]
 *   "get_user_name" -> ["get", "user", "name"]
 *   "GET_USER_NAME" -> ["get", "user", "name"]
 *   "get-user-name" -> ["get", "user", "name"]
 *   "XMLParser" -> ["xml", "parser"]
 *   "parseHTTPResponse" -> ["parse", "http", "response"]
 *
 * Returns number of words extracted.
 */
int bore_split_identifier(const char *ident, char **words, int max_words)
{
    if (!ident || !words || max_words <= 0)
        return 0;

    int count = 0;
    const char *p = ident;
    char wordbuf[BORE_MAX_WORD];
    int wordlen = 0;

    /* Helper to emit current word */
    #define EMIT_WORD() do { \
        if (wordlen > 0 && count < max_words) { \
            wordbuf[wordlen] = '\0'; \
            bore_str_tolower(wordbuf); \
            words[count++] = bore_strdup(wordbuf); \
            wordlen = 0; \
        } \
    } while (0)

    while (*p) {
        int c = (unsigned char)*p;
        int next = (unsigned char)*(p + 1);

        if (c == '_' || c == '-' || c == '.') {
            /* Delimiter - emit current word and skip */
            EMIT_WORD();
            p++;
            continue;
        }

        if (!isalnum(c)) {
            /* Non-identifier character - emit and skip */
            EMIT_WORD();
            p++;
            continue;
        }

        /* Check for camelCase/PascalCase transitions */
        bool is_upper = isupper(c) != 0;
        bool next_is_lower = next && (islower(next) != 0);
        bool next_is_upper = next && (isupper(next) != 0);

        /* Add character to current word */
        if (wordlen < BORE_MAX_WORD - 1) {
            wordbuf[wordlen++] = (char)c;
        }

        /* Decide if we should break after this character */
        if (is_upper && next_is_lower && wordlen > 1) {
            /*
             * Transition like "XMLParser" -> "XML" + "Parser"
             * We've already added 'P', so back up and emit "XML"
             */
            wordlen--;  /* Remove the 'P' we just added */
            EMIT_WORD();
            wordbuf[wordlen++] = (char)c;  /* Start new word with 'P' */
        } else if (!is_upper && next_is_upper) {
            /*
             * Transition like "getUser" -> "get" + "User"
             * Emit current word after lowercase before uppercase
             */
            EMIT_WORD();
        }

        p++;
    }

    /* Emit final word */
    EMIT_WORD();

    #undef EMIT_WORD

    return count;
}

void bore_free_words(char **words, int count)
{
    if (!words) return;
    for (int i = 0; i < count; i++) {
        free(words[i]);
    }
}
