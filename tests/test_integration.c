/*
 * test_integration.c - Integration tests for bore internal APIs
 *
 * Tests patterns, symbols, search query parsing, language detection,
 * stopwords, and file utilities with broader coverage than unit tests.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>

#include "../src/bore.h"
#include "../src/patterns.h"
#include "../src/symbols.h"
#include "../src/dataflow.h"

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
 * Language Detection Tests
 * ============================================================================ */

static int test_detect_c(void)
{
    return bore_detect_language("foo.c") == BORE_LANG_C &&
           bore_detect_language("foo.h") == BORE_LANG_C;
}

static int test_detect_python(void)
{
    return bore_detect_language("main.py") == BORE_LANG_PYTHON &&
           bore_detect_language("stubs.pyi") == BORE_LANG_PYTHON;
}

static int test_detect_go(void)
{
    return bore_detect_language("main.go") == BORE_LANG_GO;
}

static int test_detect_javascript(void)
{
    return bore_detect_language("app.js") == BORE_LANG_JAVASCRIPT &&
           bore_detect_language("app.jsx") == BORE_LANG_JAVASCRIPT &&
           bore_detect_language("lib.mjs") == BORE_LANG_JAVASCRIPT;
}

static int test_detect_typescript(void)
{
    return bore_detect_language("app.ts") == BORE_LANG_TYPESCRIPT &&
           bore_detect_language("app.tsx") == BORE_LANG_TYPESCRIPT;
}

static int test_detect_rust(void)
{
    return bore_detect_language("lib.rs") == BORE_LANG_RUST;
}

static int test_detect_java(void)
{
    return bore_detect_language("Main.java") == BORE_LANG_JAVA;
}

static int test_detect_ruby(void)
{
    return bore_detect_language("app.rb") == BORE_LANG_RUBY;
}

static int test_detect_swift(void)
{
    return bore_detect_language("main.swift") == BORE_LANG_SWIFT;
}

static int test_detect_zig(void)
{
    return bore_detect_language("build.zig") == BORE_LANG_ZIG;
}

static int test_detect_ocaml(void)
{
    return bore_detect_language("main.ml") == BORE_LANG_OCAML &&
           bore_detect_language("sig.mli") == BORE_LANG_OCAML;
}

static int test_detect_unknown(void)
{
    return bore_detect_language("readme.xyz") == BORE_LANG_UNKNOWN &&
           bore_detect_language("noext") == BORE_LANG_UNKNOWN &&
           bore_detect_language(NULL) == BORE_LANG_UNKNOWN;
}

/* ============================================================================
 * Definition/Reference Detection Tests
 * ============================================================================ */

static int test_c_func_def(void)
{
    bore_match_type_t m = bore_check_definition(
        "int myFunc(int a, int b)", "myFunc", BORE_LANG_C, false);
    return m == BORE_MATCH_DEFINITION;
}

static int test_c_func_call(void)
{
    bore_match_type_t m = bore_check_definition(
        "    result = myFunc(arg);", "myFunc", BORE_LANG_C, false);
    return m == BORE_MATCH_REFERENCE;
}

static int test_c_struct_def(void)
{
    bore_match_type_t m = bore_check_definition(
        "struct MyStruct {", "MyStruct", BORE_LANG_C, false);
    return m == BORE_MATCH_DEFINITION;
}

static int test_python_func_def(void)
{
    bore_match_type_t m = bore_check_definition(
        "def myFunc(self, arg):", "myFunc", BORE_LANG_PYTHON, false);
    return m == BORE_MATCH_DEFINITION;
}

static int test_python_class_def(void)
{
    bore_match_type_t m = bore_check_definition(
        "class MyClass:", "MyClass", BORE_LANG_PYTHON, false);
    return m == BORE_MATCH_DEFINITION;
}

static int test_python_func_ref(void)
{
    bore_match_type_t m = bore_check_definition(
        "    myFunc(arg)", "myFunc", BORE_LANG_PYTHON, false);
    return m == BORE_MATCH_REFERENCE;
}

static int test_go_func_def(void)
{
    bore_match_type_t m = bore_check_definition(
        "func myFunc(a int) error {", "myFunc", BORE_LANG_GO, false);
    return m == BORE_MATCH_DEFINITION;
}

static int test_go_method_def(void)
{
    bore_match_type_t m = bore_check_definition(
        "func (r *Repo) GetUser(id int) (*User, error) {",
        "GetUser", BORE_LANG_GO, false);
    return m == BORE_MATCH_DEFINITION;
}

static int test_go_type_def(void)
{
    bore_match_type_t m = bore_check_definition(
        "type MyStruct struct {", "MyStruct", BORE_LANG_GO, false);
    return m == BORE_MATCH_DEFINITION;
}

static int test_rust_fn_def(void)
{
    bore_match_type_t m = bore_check_definition(
        "fn myFunc(a: i32) -> i32 {", "myFunc", BORE_LANG_RUST, false);
    return m == BORE_MATCH_DEFINITION;
}

static int test_rust_pub_fn_def(void)
{
    bore_match_type_t m = bore_check_definition(
        "pub fn myFunc(a: &str) -> Result<()> {", "myFunc", BORE_LANG_RUST, false);
    return m == BORE_MATCH_DEFINITION;
}

static int test_rust_struct_def(void)
{
    bore_match_type_t m = bore_check_definition(
        "pub struct MyStruct {", "MyStruct", BORE_LANG_RUST, false);
    return m == BORE_MATCH_DEFINITION;
}

static int test_java_method_def(void)
{
    bore_match_type_t m = bore_check_definition(
        "    public void myFunc(String arg) {", "myFunc", BORE_LANG_JAVA, false);
    return m == BORE_MATCH_DEFINITION;
}

static int test_java_class_def(void)
{
    bore_match_type_t m = bore_check_definition(
        "public class MyClass {", "MyClass", BORE_LANG_JAVA, false);
    return m == BORE_MATCH_DEFINITION;
}

static int test_js_function_def(void)
{
    bore_match_type_t m = bore_check_definition(
        "function myFunc(a, b) {", "myFunc", BORE_LANG_JAVASCRIPT, false);
    return m == BORE_MATCH_DEFINITION;
}

static int test_js_const_def(void)
{
    bore_match_type_t m = bore_check_definition(
        "const myFunc = (a) => {", "myFunc", BORE_LANG_JAVASCRIPT, false);
    return m == BORE_MATCH_DEFINITION;
}

static int test_js_class_def(void)
{
    bore_match_type_t m = bore_check_definition(
        "class MyClass {", "MyClass", BORE_LANG_JAVASCRIPT, false);
    return m == BORE_MATCH_DEFINITION;
}

static int test_ruby_def(void)
{
    bore_match_type_t m = bore_check_definition(
        "  def myFunc(arg)", "myFunc", BORE_LANG_RUBY, false);
    return m == BORE_MATCH_DEFINITION;
}

static int test_ruby_class_def(void)
{
    bore_match_type_t m = bore_check_definition(
        "class MyClass", "MyClass", BORE_LANG_RUBY, false);
    return m == BORE_MATCH_DEFINITION;
}

static int test_ocaml_let_def(void)
{
    bore_match_type_t m = bore_check_definition(
        "let myFunc x y =", "myFunc", BORE_LANG_OCAML, false);
    return m == BORE_MATCH_DEFINITION;
}

static int test_ocaml_let_rec_def(void)
{
    bore_match_type_t m = bore_check_definition(
        "let rec myFunc x =", "myFunc", BORE_LANG_OCAML, false);
    return m == BORE_MATCH_DEFINITION;
}

static int test_def_ignore_case(void)
{
    bore_match_type_t m = bore_check_definition(
        "def myfunc(arg):", "MyFunc", BORE_LANG_PYTHON, true);
    return m == BORE_MATCH_DEFINITION;
}

static int test_def_no_match(void)
{
    bore_match_type_t m = bore_check_definition(
        "x = 1 + 2", "myFunc", BORE_LANG_C, false);
    return m == BORE_MATCH_NONE;
}

static int test_def_null_inputs(void)
{
    return bore_check_definition(NULL, "id", BORE_LANG_C, false) == BORE_MATCH_NONE &&
           bore_check_definition("line", NULL, BORE_LANG_C, false) == BORE_MATCH_NONE &&
           bore_check_definition("line", "", BORE_LANG_C, false) == BORE_MATCH_NONE;
}

/* ============================================================================
 * Query Parsing Tests
 * ============================================================================ */

static int test_parse_single_term(void)
{
    bore_opts_t opts = { .exact_match = true };
    bore_query_t *q = bore_parse_query("hello", &opts);
    if (!q) return 0;

    int ok = (q->term_count == 1 &&
              q->expansions[0].count == 1 &&
              strcmp(q->expansions[0].terms[0], "hello") == 0);

    bore_free_query(q);
    return ok;
}

static int test_parse_multi_term(void)
{
    bore_opts_t opts = { .exact_match = true };
    bore_query_t *q = bore_parse_query("fetch user", &opts);
    if (!q) return 0;

    int ok = (q->term_count == 2 &&
              strcmp(q->expansions[0].terms[0], "fetch") == 0 &&
              strcmp(q->expansions[1].terms[0], "user") == 0);

    bore_free_query(q);
    return ok;
}

static int test_parse_splits_identifiers(void)
{
    bore_opts_t opts = { .exact_match = false };
    bore_query_t *q = bore_parse_query("getUserName", &opts);
    if (!q) return 0;

    /* In non-exact mode, getUserName should be split into get, user, name */
    int ok = (q->term_count == 1 && q->expansions[0].count >= 3);

    bore_free_query(q);
    return ok;
}

static int test_parse_exact_no_split(void)
{
    bore_opts_t opts = { .exact_match = true };
    bore_query_t *q = bore_parse_query("getUserName", &opts);
    if (!q) return 0;

    /* In exact mode, getUserName should remain as single term */
    int ok = (q->term_count == 1 &&
              q->expansions[0].count == 1 &&
              strcmp(q->expansions[0].terms[0], "getUserName") == 0);

    bore_free_query(q);
    return ok;
}

static int test_parse_case_insensitive(void)
{
    bore_opts_t opts = { .exact_match = true, .ignore_case = true };
    bore_query_t *q = bore_parse_query("Hello", &opts);
    if (!q) return 0;

    int ok = (q->term_count == 1 &&
              strcmp(q->expansions[0].terms[0], "hello") == 0);

    bore_free_query(q);
    return ok;
}

/* ============================================================================
 * Stopword / Skip Expansion Tests
 * ============================================================================ */

static int test_skip_short_terms(void)
{
    /* Single character and two-char terms should skip expansion */
    return bore_should_skip_expansion("x") &&
           bore_should_skip_expansion("ab") &&
           bore_should_skip_expansion("i");
}

static int test_skip_stopwords(void)
{
    /* Common programming keywords should skip expansion */
    return bore_should_skip_expansion("if") &&
           bore_should_skip_expansion("return") &&
           bore_should_skip_expansion("class");
}

static int test_no_skip_normal_terms(void)
{
    /* Normal terms should NOT skip expansion */
    return !bore_should_skip_expansion("fetch") &&
           !bore_should_skip_expansion("calculate") &&
           !bore_should_skip_expansion("validate");
}

static int test_skip_null(void)
{
    return bore_should_skip_expansion(NULL);
}

/* ============================================================================
 * File Utility Tests
 * ============================================================================ */

static int test_file_exists(void)
{
    return bore_file_exists("tests/fixtures/sample.c") &&
           !bore_file_exists("tests/fixtures/nonexistent.xyz");
}

static int test_is_directory(void)
{
    return bore_is_directory("tests/fixtures") &&
           !bore_is_directory("tests/fixtures/sample.c") &&
           !bore_is_directory("tests/fixtures/nonexistent");
}

static int test_join_path(void)
{
    char *p1 = bore_join_path("tests", "fixtures");
    char *p2 = bore_join_path("tests/", "fixtures");
    char *p3 = bore_join_path("", "fixtures");
    char *p4 = bore_join_path("tests", "");

    int ok = (strcmp(p1, "tests/fixtures") == 0 &&
              strcmp(p2, "tests/fixtures") == 0 &&
              strcmp(p3, "fixtures") == 0 &&
              strcmp(p4, "tests") == 0);

    free(p1); free(p2); free(p3); free(p4);
    return ok;
}

static int test_read_file(void)
{
    size_t len = 0;
    char *content = bore_read_file("tests/fixtures/sample.c", &len);
    if (!content) return 0;

    int ok = (len > 0 && strstr(content, "create_user") != NULL);

    free(content);
    return ok;
}

static int test_read_file_nonexistent(void)
{
    size_t len = 0;
    char *content = bore_read_file("tests/fixtures/nonexistent.xyz", &len);
    return content == NULL;
}

static int test_is_text_file(void)
{
    return bore_is_text_file("tests/fixtures/sample.c");
}

/* ============================================================================
 * Symbol Index Tests
 * ============================================================================ */

static int test_index_create_free(void)
{
    bore_symbol_index_t *idx = bore_index_new();
    if (!idx) return 0;

    /* Should have zero symbols initially */
    int ok = (idx->symbol_count == 0 &&
              idx->call_edge_count == 0 &&
              idx->import_edge_count == 0);

    bore_index_free(idx);
    return ok;
}

static int test_index_build(void)
{
    bore_symbol_index_t *idx = bore_index_new();
    if (!idx) return 0;

    int rc = bore_index_build(idx, "tests/fixtures", true);
    int ok = (rc == 0 && idx->symbol_count > 0);

    bore_index_free(idx);
    return ok;
}

static int test_index_find_symbol(void)
{
    bore_symbol_index_t *idx = bore_index_new();
    if (!idx) return 0;

    bore_index_build(idx, "tests/fixtures", true);

    int count = 0;
    bore_symbol_t **syms = bore_index_find(idx, "create_user", &count);

    int ok = (count > 0 && syms != NULL);

    free(syms);
    bore_index_free(idx);
    return ok;
}

static int test_index_callers(void)
{
    bore_symbol_index_t *idx = bore_index_new();
    if (!idx) return 0;

    bore_index_build(idx, "tests/fixtures", true);

    int count = 0;
    bore_call_edge_t **edges = bore_index_callers(idx, "create_user", &count);

    int ok = (count > 0 && edges != NULL);

    free(edges);
    bore_index_free(idx);
    return ok;
}

static int test_index_calls(void)
{
    bore_symbol_index_t *idx = bore_index_new();
    if (!idx) return 0;

    bore_index_build(idx, "tests/fixtures", true);

    int count = 0;
    bore_call_edge_t **edges = bore_index_calls(idx, "main", &count);

    int ok = (count > 0 && edges != NULL);

    free(edges);
    bore_index_free(idx);
    return ok;
}

static int test_index_imports(void)
{
    bore_symbol_index_t *idx = bore_index_new();
    if (!idx) return 0;

    bore_index_build(idx, "tests/fixtures", true);

    int count = 0;
    bore_import_edge_t **edges = bore_index_imported_by(idx, "json", &count);

    int ok = (count > 0 && edges != NULL);

    free(edges);
    bore_index_free(idx);
    return ok;
}

/* ============================================================================
 * Language Name Tests
 * ============================================================================ */

static int test_lang_name(void)
{
    return strcmp(bore_lang_name(BORE_LANG_C), "c") == 0 &&
           strcmp(bore_lang_name(BORE_LANG_PYTHON), "python") == 0 &&
           strcmp(bore_lang_name(BORE_LANG_GO), "go") == 0 &&
           strcmp(bore_lang_name(BORE_LANG_RUST), "rust") == 0 &&
           strcmp(bore_lang_name(BORE_LANG_UNKNOWN), "unknown") == 0;
}

static int test_sym_kind_name(void)
{
    /* Just test that it returns non-NULL strings */
    return bore_sym_kind_name(BORE_SYM_FUNCTION) != NULL &&
           bore_sym_kind_name(BORE_SYM_CLASS) != NULL &&
           bore_sym_kind_name(BORE_SYM_UNKNOWN) != NULL;
}

/* ============================================================================
 * Main
 * ============================================================================ */

int main(void)
{
    printf("Running bore integration tests...\n\n");

    printf("Language detection:\n");
    TEST(detect_c);
    TEST(detect_python);
    TEST(detect_go);
    TEST(detect_javascript);
    TEST(detect_typescript);
    TEST(detect_rust);
    TEST(detect_java);
    TEST(detect_ruby);
    TEST(detect_swift);
    TEST(detect_zig);
    TEST(detect_ocaml);
    TEST(detect_unknown);

    printf("\nDefinition/reference detection:\n");
    TEST(c_func_def);
    TEST(c_func_call);
    TEST(c_struct_def);
    TEST(python_func_def);
    TEST(python_class_def);
    TEST(python_func_ref);
    TEST(go_func_def);
    TEST(go_method_def);
    TEST(go_type_def);
    TEST(rust_fn_def);
    TEST(rust_pub_fn_def);
    TEST(rust_struct_def);
    TEST(java_method_def);
    TEST(java_class_def);
    TEST(js_function_def);
    TEST(js_const_def);
    TEST(js_class_def);
    TEST(ruby_def);
    TEST(ruby_class_def);
    TEST(ocaml_let_def);
    TEST(ocaml_let_rec_def);
    TEST(def_ignore_case);
    TEST(def_no_match);
    TEST(def_null_inputs);

    printf("\nQuery parsing:\n");
    TEST(parse_single_term);
    TEST(parse_multi_term);
    TEST(parse_splits_identifiers);
    TEST(parse_exact_no_split);
    TEST(parse_case_insensitive);

    printf("\nStopword/expansion skipping:\n");
    TEST(skip_short_terms);
    TEST(skip_stopwords);
    TEST(no_skip_normal_terms);
    TEST(skip_null);

    printf("\nFile utilities:\n");
    TEST(file_exists);
    TEST(is_directory);
    TEST(join_path);
    TEST(read_file);
    TEST(read_file_nonexistent);
    TEST(is_text_file);

    printf("\nSymbol index:\n");
    TEST(index_create_free);
    TEST(index_build);
    TEST(index_find_symbol);
    TEST(index_callers);
    TEST(index_calls);
    TEST(index_imports);

    printf("\nLanguage/symbol names:\n");
    TEST(lang_name);
    TEST(sym_kind_name);

    printf("\n%d/%d tests passed\n", tests_passed, tests_run);

    return tests_passed == tests_run ? 0 : 1;
}
