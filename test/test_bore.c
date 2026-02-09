/*
 * test_bore.c - Unit tests for bore
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include "../src/bore.h"

static int tests_run = 0;
static int tests_passed = 0;

#define TEST(name) do { \
    printf("  %s... ", #name); \
    tests_run++; \
    if (test_##name()) { \
        printf("PASS\n"); \
        tests_passed++; \
    } else { \
        printf("FAIL\n"); \
    } \
} while (0)

/* ============================================================================
 * Split Tests
 * ============================================================================ */

static int test_split_camelCase(void)
{
    char *words[10];
    int count = bore_split_identifier("getUserName", words, 10);

    if (count != 3) return 0;
    if (strcmp(words[0], "get") != 0) return 0;
    if (strcmp(words[1], "user") != 0) return 0;
    if (strcmp(words[2], "name") != 0) return 0;

    bore_free_words(words, count);
    return 1;
}

static int test_split_snake_case(void)
{
    char *words[10];
    int count = bore_split_identifier("get_user_name", words, 10);

    if (count != 3) return 0;
    if (strcmp(words[0], "get") != 0) return 0;
    if (strcmp(words[1], "user") != 0) return 0;
    if (strcmp(words[2], "name") != 0) return 0;

    bore_free_words(words, count);
    return 1;
}

static int test_split_SCREAMING_SNAKE(void)
{
    char *words[10];
    int count = bore_split_identifier("GET_USER_NAME", words, 10);

    if (count != 3) return 0;
    if (strcmp(words[0], "get") != 0) return 0;
    if (strcmp(words[1], "user") != 0) return 0;
    if (strcmp(words[2], "name") != 0) return 0;

    bore_free_words(words, count);
    return 1;
}

static int test_split_kebab_case(void)
{
    char *words[10];
    int count = bore_split_identifier("get-user-name", words, 10);

    if (count != 3) return 0;
    if (strcmp(words[0], "get") != 0) return 0;
    if (strcmp(words[1], "user") != 0) return 0;
    if (strcmp(words[2], "name") != 0) return 0;

    bore_free_words(words, count);
    return 1;
}

static int test_split_XMLParser(void)
{
    char *words[10];
    int count = bore_split_identifier("XMLParser", words, 10);

    if (count != 2) return 0;
    if (strcmp(words[0], "xml") != 0) return 0;
    if (strcmp(words[1], "parser") != 0) return 0;

    bore_free_words(words, count);
    return 1;
}

static int test_split_parseHTTPResponse(void)
{
    char *words[10];
    int count = bore_split_identifier("parseHTTPResponse", words, 10);

    if (count != 3) return 0;
    if (strcmp(words[0], "parse") != 0) return 0;
    if (strcmp(words[1], "http") != 0) return 0;
    if (strcmp(words[2], "response") != 0) return 0;

    bore_free_words(words, count);
    return 1;
}

static int test_split_single_word(void)
{
    char *words[10];
    int count = bore_split_identifier("fetch", words, 10);

    if (count != 1) return 0;
    if (strcmp(words[0], "fetch") != 0) return 0;

    bore_free_words(words, count);
    return 1;
}

/* ============================================================================
 * Addendum Tests
 * ============================================================================ */

static int test_addendum_abbreviations(void)
{
    bore_addendum_init();

    const char *synonyms[32];
    int count = bore_addendum_lookup("func", synonyms, 32);

    /* Should find function, fn, method, etc. */
    if (count < 3) {
        bore_addendum_cleanup();
        return 0;
    }

    /* Check that "function" is in the synonyms */
    int found_function = 0;
    for (int i = 0; i < count; i++) {
        if (strcmp(synonyms[i], "function") == 0) {
            found_function = 1;
            break;
        }
    }

    bore_addendum_cleanup();
    return found_function;
}

static int test_addendum_crud_operations(void)
{
    bore_addendum_init();

    const char *synonyms[32];
    int count = bore_addendum_lookup("get", synonyms, 32);

    /* get should find fetch, retrieve, etc. */
    if (count < 3) {
        bore_addendum_cleanup();
        return 0;
    }

    int found_fetch = 0;
    for (int i = 0; i < count; i++) {
        if (strcmp(synonyms[i], "fetch") == 0) {
            found_fetch = 1;
            break;
        }
    }

    bore_addendum_cleanup();
    return found_fetch;
}

static int test_addendum_not_found(void)
{
    bore_addendum_init();

    const char *synonyms[32];
    int count = bore_addendum_lookup("xyzzy", synonyms, 32);

    bore_addendum_cleanup();
    return count == 0;
}

/* ============================================================================
 * WordNet Tests
 * ============================================================================ */

static int test_wordnet_verbs(void)
{
    bore_wordnet_init();

    const char *synonyms[32];
    int count = bore_wordnet_lookup("create", synonyms, 32);

    /* Should find make, produce, generate, etc. */
    if (count < 2) {
        bore_wordnet_cleanup();
        return 0;
    }

    int found_make = 0;
    for (int i = 0; i < count; i++) {
        if (strcmp(synonyms[i], "make") == 0) {
            found_make = 1;
            break;
        }
    }

    bore_wordnet_cleanup();
    return found_make;
}

static int test_wordnet_nouns(void)
{
    bore_wordnet_init();

    const char *synonyms[32];
    int count = bore_wordnet_lookup("error", synonyms, 32);

    /* Should find mistake, fault, bug, etc. */
    if (count < 2) {
        bore_wordnet_cleanup();
        return 0;
    }

    int found_bug = 0;
    for (int i = 0; i < count; i++) {
        if (strcmp(synonyms[i], "bug") == 0) {
            found_bug = 1;
            break;
        }
    }

    bore_wordnet_cleanup();
    return found_bug;
}

static int test_wordnet_not_found(void)
{
    bore_wordnet_init();

    const char *synonyms[32];
    int count = bore_wordnet_lookup("asdfghjkl", synonyms, 32);

    bore_wordnet_cleanup();
    return count == 0;
}

/* ============================================================================
 * Utility Tests
 * ============================================================================ */

static int test_str_tolower(void)
{
    char buf[] = "HelloWorld";
    bore_str_tolower(buf);
    return strcmp(buf, "helloworld") == 0;
}

static int test_str_eq_nocase(void)
{
    if (!bore_str_eq_nocase("Hello", "hello")) return 0;
    if (!bore_str_eq_nocase("WORLD", "world")) return 0;
    if (bore_str_eq_nocase("Hello", "World")) return 0;
    if (!bore_str_eq_nocase("", "")) return 0;
    return 1;
}

static int test_strdup(void)
{
    char *dup = bore_strdup("test string");
    if (!dup) return 0;
    int result = strcmp(dup, "test string") == 0;
    free(dup);
    return result;
}

static int test_strndup(void)
{
    char *dup = bore_strndup("test string", 4);
    if (!dup) return 0;
    int result = strcmp(dup, "test") == 0;
    free(dup);
    return result;
}

/* ============================================================================
 * Main
 * ============================================================================ */

int main(void)
{
    printf("Running bore tests...\n\n");

    printf("Split tests:\n");
    TEST(split_camelCase);
    TEST(split_snake_case);
    TEST(split_SCREAMING_SNAKE);
    TEST(split_kebab_case);
    TEST(split_XMLParser);
    TEST(split_parseHTTPResponse);
    TEST(split_single_word);

    printf("\nAddendum tests:\n");
    TEST(addendum_abbreviations);
    TEST(addendum_crud_operations);
    TEST(addendum_not_found);

    printf("\nWordNet tests:\n");
    TEST(wordnet_verbs);
    TEST(wordnet_nouns);
    TEST(wordnet_not_found);

    printf("\nUtility tests:\n");
    TEST(str_tolower);
    TEST(str_eq_nocase);
    TEST(strdup);
    TEST(strndup);

    printf("\n%d/%d tests passed\n", tests_passed, tests_run);

    return tests_passed == tests_run ? 0 : 1;
}
